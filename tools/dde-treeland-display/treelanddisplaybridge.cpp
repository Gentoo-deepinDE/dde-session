// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "treelanddisplaybridge.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusVariant>
#include <QDebug>
#include <QGuiApplication>
#include <QLocale>
#include <QMetaObject>
#include <QScreen>
#include <QVariantMap>
#include <QtGui/qguiapplication_platform.h>
#include <QtGui/qscreen_platform.h>

#include <wayland-client-core.h>

namespace {
const char kServiceName[] = "org.deepin.dde.Display1";
const char kInterfaceName[] = "org.deepin.dde.Display1";
const char kObjectPath[] = "/org/deepin/dde/Display1";
const char kMonitorInterface[] = "org.deepin.dde.Display1.Monitor";

quint32 kNeutralColorTemp = 6500;
quint32 kEyeComfortColorTemp = 3500;
quint32 kColorTempWarmThreshold = 6000;

wl_output *wlOutputForScreen(QScreen *screen)
{
    if (!screen)
        return nullptr;
    auto *native = screen->nativeInterface<QNativeInterface::QWaylandScreen>();
    if (!native)
        return nullptr;
    return native->output();
}

bool screenStillPresent(QScreen *screen)
{
    if (!screen)
        return false;
    const auto screens = QGuiApplication::screens();
    for (QScreen *s : screens) {
        if (s == screen)
            return true;
    }
    return false;
}
} // namespace

// ── UuidReceiver ────────────────────────────────────────────────────

UuidReceiver::UuidReceiver(::treeland_output_uuid_v1 *object, QScreen *screen, QObject *parent)
    : QObject(parent)
    , QtWayland::treeland_output_uuid_v1(object)
    , m_screen(screen)
{
}

UuidReceiver::~UuidReceiver()
{
    if (isInitialized())
        destroy();
}

void UuidReceiver::treeland_output_uuid_v1_uuid(const QString &uuid)
{
    Q_EMIT uuidReceived(m_screen, uuid);
}

// ── UuidManager ─────────────────────────────────────────────────────

UuidManager::UuidManager(QObject *parent)
    : QWaylandClientExtensionTemplate<UuidManager>(1)
{
    setParent(parent);
    connect(this, &QWaylandClientExtension::activeChanged, this, [this]() {
        if (!isActive()) {
            clearRequests();
            return;
        }
        const auto screens = QGuiApplication::screens();
        for (QScreen *screen : screens)
            requestForScreen(screen);
    });
}

UuidManager::~UuidManager()
{
    clearRequests();
    if (isInitialized())
        destroy();
}

void UuidManager::requestForScreen(QScreen *screen)
{
    if (!isActive() || !screen || m_receivers.contains(screen))
        return;

    wl_output *output = wlOutputForScreen(screen);
    if (!output)
        return;

    ::treeland_output_uuid_v1 *raw = get_uuid(output);
    if (!raw)
        return;

    auto *receiver = new UuidReceiver(raw, screen, this);
    connect(receiver, &UuidReceiver::uuidReceived, this, &UuidManager::uuidReceived);
    m_receivers.insert(screen, receiver);
}

void UuidManager::removeScreen(QScreen *screen)
{
    UuidReceiver *receiver = m_receivers.take(screen);
    if (receiver) {
        receiver->disconnect(this);
        receiver->deleteLater();
    }
}

void UuidManager::clearRequests()
{
    const auto receivers = m_receivers;
    m_receivers.clear();
    for (UuidReceiver *receiver : receivers) {
        if (!receiver)
            continue;
        receiver->disconnect(this);
        receiver->deleteLater();
    }
}

// ── OutputManager ───────────────────────────────────────────────────

OutputManager::OutputManager(QObject *parent)
    : QWaylandClientExtensionTemplate<OutputManager>(1)
{
    setParent(parent);
}

OutputManager::~OutputManager()
{
    if (isInitialized())
        destroy();
}

void OutputManager::setPrimaryOutput(const QString &uuid)
{
    if (!isActive() || !isInitialized())
        return;
    QtWayland::treeland_output_manager_v2::set_primary_output(uuid);
}

::treeland_output_picture_control_v2 *OutputManager::createPictureControl(const QString &uuid)
{
    if (!isActive() || !isInitialized() || uuid.isEmpty())
        return nullptr;
    return get_picture_control(uuid);
}

void OutputManager::treeland_output_manager_v2_primary_output(const QString &uuid)
{
    Q_EMIT primaryOutputChanged(uuid);
}

void OutputManager::treeland_output_manager_v2_primary_output_failed(uint32_t reason)
{
    Q_EMIT primaryOutputFailed(reason);
}

// ── PictureControl ──────────────────────────────────────────────────

PictureControl::PictureControl(::treeland_output_picture_control_v2 *object, const QString &uuid, QObject *parent)
    : QObject(parent)
    , QtWayland::treeland_output_picture_control_v2(object)
    , m_uuid(uuid)
    , m_invalid(false)
{
}

PictureControl::~PictureControl()
{
    if (isInitialized() && !m_invalid)
        destroy();
}

void PictureControl::requestBrightness(double percent)
{
    if (m_invalid || !isInitialized())
        return;
    if (percent < 0.0 || percent > 100.0)
        percent = qBound(0.0, percent, 100.0);
    set_brightness(wl_fixed_from_double(percent));
    commit();
}

void PictureControl::requestColorTemperature(uint32_t kelvin)
{
    if (m_invalid || !isInitialized())
        return;
    if (kelvin < 1000)
        kelvin = 1000;
    if (kelvin > 20000)
        kelvin = 20000;
    set_color_temperature(kelvin);
    commit();
}

void PictureControl::treeland_output_picture_control_v2_brightness(int32_t brightness)
{
    Q_EMIT brightnessReported(m_uuid, wl_fixed_to_double(brightness));
}

void PictureControl::treeland_output_picture_control_v2_color_temperature(uint32_t temperature)
{
    Q_EMIT colorTemperatureReported(m_uuid, temperature);
}

void PictureControl::treeland_output_picture_control_v2_result(uint32_t result)
{
    if (result == QtWayland::treeland_output_picture_control_v2::commit_result_invalid_output)
        m_invalid = true;
    Q_EMIT commitResult(m_uuid, result);
}

// ── Display1Monitor ─────────────────────────────────────────────────

Display1Monitor::Display1Monitor(const QString &name, QObject *parent)
    : QObject(parent)
    , m_name(name)
    , m_enabled(true)
    , m_x(0)
    , m_y(0)
    , m_width(0)
    , m_height(0)
    , m_refreshRate(60.0)
    , m_mmWidth(0)
    , m_mmHeight(0)
    , m_fillMode(QStringLiteral("None"))
{
}

void Display1Monitor::setName(const QString &name)
{
    if (m_name == name)
        return;
    m_name = name;
    Q_EMIT nameChanged();
}

void Display1Monitor::setEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    Q_EMIT enabledChanged();
}

void Display1Monitor::setGeometry(short x, short y, ushort w, ushort h, double refresh, uint mmw, uint mmh)
{
    m_x = x;
    m_y = y;
    m_width = w;
    m_height = h;
    m_refreshRate = refresh;
    m_mmWidth = mmw;
    m_mmHeight = mmh;
    Q_EMIT geometryChanged();
}

void Display1Monitor::setCurrentFillMode(const QString &mode)
{
    if (m_fillMode == mode)
        return;
    m_fillMode = mode;
    Q_EMIT currentFillModeChanged();
}

void Display1Monitor::Enable(bool enable)
{
    setEnabled(enable);
}

void Display1Monitor::SetMode(uint mode)
{
    Q_UNUSED(mode)
}

void Display1Monitor::SetModeBySize(ushort w, ushort h)
{
    Q_UNUSED(w)
    Q_UNUSED(h)
}

void Display1Monitor::SetPosition(short x, short y)
{
    Q_UNUSED(x)
    Q_UNUSED(y)
}

void Display1Monitor::SetReflect(ushort reflect)
{
    Q_UNUSED(reflect)
}

void Display1Monitor::SetRotation(ushort rotation)
{
    Q_UNUSED(rotation)
}

// ── TreelandDisplayBridge ───────────────────────────────────────────

TreelandDisplayBridge::TreelandDisplayBridge(QObject *parent)
    : QObject(parent)
    , m_uuidManager(new UuidManager(this))
    , m_outputManager(new OutputManager(this))
    , m_nextMonitorId(0)
    , m_displayMode(2)
    , m_colorTempEnabled(false)
    , m_supportColorTemp(false)
    , m_lastWarmTemp(kEyeComfortColorTemp)
{
    qRegisterMetaType<BrightnessMap>("BrightnessMap");
    qDBusRegisterMetaType<BrightnessMap>();
    qRegisterMetaType<DisplayObjectPathList>("DisplayObjectPathList");
    qDBusRegisterMetaType<DisplayObjectPathList>();

    connect(m_uuidManager, &UuidManager::uuidReceived, this, &TreelandDisplayBridge::onUuidReceived);
    connect(m_outputManager, &OutputManager::primaryOutputChanged, this, &TreelandDisplayBridge::onPrimaryOutputChanged);
    connect(m_uuidManager, &QWaylandClientExtension::activeChanged, this, &TreelandDisplayBridge::onUuidManagerActiveChanged);
    connect(m_outputManager, &QWaylandClientExtension::activeChanged, this, &TreelandDisplayBridge::onOutputManagerActiveChanged);
    connect(qApp, &QGuiApplication::screenAdded, this, &TreelandDisplayBridge::onScreenAdded);
    connect(qApp, &QGuiApplication::screenRemoved, this, &TreelandDisplayBridge::onScreenRemoved);
    connect(qApp, &QGuiApplication::primaryScreenChanged, this, &TreelandDisplayBridge::updateScreenGeometry);

    qInfo() << "dde-treeland-display: starting bridge"
            << "uuid-manager-active:" << m_uuidManager->isActive()
            << "output-manager-active:" << m_outputManager->isActive();
}

TreelandDisplayBridge::~TreelandDisplayBridge()
{
    clearAllMonitors();
}

void TreelandDisplayBridge::requestUuidsForScreens()
{
    if (!m_uuidManager || !m_uuidManager->isActive())
        return;
    const auto screens = QGuiApplication::screens();
    for (QScreen *screen : screens)
        m_uuidManager->requestForScreen(screen);
}

void TreelandDisplayBridge::onUuidManagerActiveChanged()
{
    if (!m_uuidManager->isActive()) {
        qWarning() << "dde-treeland-display: datacontroller uuid manager went inactive, clearing monitors";
        clearAllMonitors();
        return;
    }
    qInfo() << "dde-treeland-display: uuid manager active";
    requestUuidsForScreens();
}

void TreelandDisplayBridge::onOutputManagerActiveChanged()
{
    if (!m_outputManager->isActive()) {
        qWarning() << "dde-treeland-display: output manager went inactive, dropping picture controls";
        const auto entries = m_entries;
        for (MonitorEntry *entry : entries) {
            destroyControl(entry);
            entry->controlReady = false;
        }
        m_supportColorTemp = false;
        Q_EMIT supportColorTemperatureChanged();
        emitPropertiesChanged(QVariantMap{{QStringLiteral("SupportColorTemperature"), false}});
        return;
    }
    qInfo() << "dde-treeland-display: output manager active";
    const auto entries = m_entries;
    for (MonitorEntry *entry : entries) {
        if (!entry->control)
            createControl(entry);
    }
}

void TreelandDisplayBridge::onScreenAdded(QScreen *screen)
{
    if (!screen)
        return;
    if (m_uuidManager && m_uuidManager->isActive())
        m_uuidManager->requestForScreen(screen);
    updateScreenGeometry();
}

void TreelandDisplayBridge::onScreenRemoved(QScreen *screen)
{
    if (!screen)
        return;
    if (m_uuidManager)
        m_uuidManager->removeScreen(screen);

    MonitorEntry *found = nullptr;
    const auto entries = m_entries;
    for (MonitorEntry *entry : entries) {
        if (entry->screen == screen) {
            found = entry;
            break;
        }
    }
    if (found)
        removeEntry(found);
    updateScreenGeometry();
}

void TreelandDisplayBridge::onUuidReceived(QScreen *screen, const QString &uuid)
{
    if (uuid.isEmpty() || !screen || !screenStillPresent(screen))
        return;

    if (m_byUuid.contains(uuid)) {
        MonitorEntry *entry = m_byUuid.value(uuid);
        if (entry->screen == screen)
            return;
        // The physical output is now represented by another screen.
        entry->screen = screen;
        const QString newName = screen->name();
        if (!newName.isEmpty() && newName != entry->name) {
            m_byName.remove(entry->name);
            entry->name = newName;
            m_byName.insert(newName, entry);
            if (entry->dbusMonitor) {
                entry->dbusMonitor->setName(newName);
                emitMonitorPropertiesChanged(entry->objectPath,
                    QVariantMap{{QStringLiteral("Name"), newName}});
            }
        }
        updatePrimaryFromUuid();
        emitPropertiesChanged(QVariantMap{{QStringLiteral("Monitors"), QVariant::fromValue(monitors())},
                                         {QStringLiteral("Brightness"), QVariant::fromValue(brightness())}});
        Q_EMIT monitorsChanged();
        Q_EMIT brightnessChanged();
        return;
    }

    // Drop a stale entry for this screen with a different uuid.
    const auto entries = m_entries;
    for (MonitorEntry *entry : entries) {
        if (entry->screen == screen && entry->uuid != uuid)
            removeEntry(entry);
    }

    MonitorEntry *entry = createEntry(screen, uuid);
    qInfo() << "dde-treeland-display: monitor" << entry->name << "uuid" << uuid;
}

TreelandDisplayBridge::MonitorEntry *TreelandDisplayBridge::createEntry(QScreen *screen, const QString &uuid)
{
    auto *entry = new MonitorEntry;
    entry->name = screen->name();
    entry->uuid = uuid;
    entry->screen = screen;
    entry->brightness = 1.0;
    entry->colorTemp = kNeutralColorTemp;

    entry->objectPath = QStringLiteral("/org/deepin/dde/Display1/Monitor/%1").arg(m_nextMonitorId++);
    entry->dbusMonitor = new Display1Monitor(entry->name, this);
    QRect geom = screen->geometry();
    QSize phys = screen->size();
    entry->dbusMonitor->setGeometry(static_cast<short>(geom.x()), static_cast<short>(geom.y()),
                                    static_cast<ushort>(phys.width()), static_cast<ushort>(phys.height()),
                                    static_cast<double>(screen->refreshRate()),
                                    static_cast<uint>(screen->physicalSize().width()),
                                    static_cast<uint>(screen->physicalSize().height()));

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(entry->objectPath, entry->dbusMonitor,
                            QDBusConnection::ExportAllSlots |
                            QDBusConnection::ExportAllProperties |
                            QDBusConnection::ExportAllSignals)) {
        qWarning() << "dde-treeland-display: failed to register monitor object" << entry->objectPath;
    }

    m_byUuid.insert(uuid, entry);
    m_byName.insert(entry->name, entry);
    m_entries.append(entry);

    if (m_outputManager && m_outputManager->isActive())
        createControl(entry);

    emitPropertiesChanged(QVariantMap{{QStringLiteral("Monitors"), QVariant::fromValue(monitors())},
                                     {QStringLiteral("Brightness"), QVariant::fromValue(brightness())}});
    Q_EMIT monitorsChanged();
    Q_EMIT brightnessChanged();
    updatePrimaryFromUuid();
    return entry;
}

void TreelandDisplayBridge::removeEntry(MonitorEntry *entry)
{
    if (!entry)
        return;
    m_entries.removeAll(entry);
    if (m_byUuid.value(entry->uuid) == entry)
        m_byUuid.remove(entry->uuid);
    if (m_byName.value(entry->name) == entry)
        m_byName.remove(entry->name);

    destroyControl(entry);

    if (entry->dbusMonitor) {
        QDBusConnection::sessionBus().unregisterObject(entry->objectPath);
        entry->dbusMonitor->deleteLater();
        entry->dbusMonitor = nullptr;
    }

    delete entry;

    updateSupportColorTemperature();
    emitPropertiesChanged(QVariantMap{{QStringLiteral("Monitors"), QVariant::fromValue(monitors())},
                                     {QStringLiteral("Brightness"), QVariant::fromValue(brightness())}});
    Q_EMIT monitorsChanged();
    Q_EMIT brightnessChanged();
    updatePrimaryFromUuid();
}

void TreelandDisplayBridge::clearAllMonitors()
{
    const auto entries = m_entries;
    for (MonitorEntry *entry : entries)
        removeEntry(entry);
    m_byUuid.clear();
    m_byName.clear();
    m_entries.clear();
    if (!m_primaryUuid.isEmpty()) {
        m_primaryUuid.clear();
        m_primaryName.clear();
        Q_EMIT primaryChanged();
        emitPropertiesChanged(QVariantMap{{QStringLiteral("Primary"), m_primaryName}});
    }
    m_supportColorTemp = false;
    Q_EMIT supportColorTemperatureChanged();
}

void TreelandDisplayBridge::createControl(MonitorEntry *entry)
{
    if (!entry || entry->control)
        return;
    if (!m_outputManager || !m_outputManager->isActive())
        return;

    ::treeland_output_picture_control_v2 *raw = m_outputManager->createPictureControl(entry->uuid);
    if (!raw)
        return;

    auto *control = new PictureControl(raw, entry->uuid, this);
    entry->control = control;
    entry->controlReady = false;
    connect(control, &PictureControl::brightnessReported, this, &TreelandDisplayBridge::onControlBrightness);
    connect(control, &PictureControl::colorTemperatureReported, this, &TreelandDisplayBridge::onControlColorTemperature);
    connect(control, &PictureControl::commitResult, this, &TreelandDisplayBridge::onControlResult);
}

void TreelandDisplayBridge::destroyControl(MonitorEntry *entry)
{
    if (!entry || !entry->control)
        return;
    PictureControl *control = entry->control;
    entry->control = nullptr;
    entry->controlReady = false;
    entry->ignoreNextColorTemp = false;
    control->disconnect(this);
    control->deleteLater();
}

void TreelandDisplayBridge::onControlBrightness(const QString &uuid, double percent)
{
    MonitorEntry *entry = m_byUuid.value(uuid);
    if (!entry || !entry->control)
        return;
    if (sender() != entry->control)
        return;

    percent = qBound(0.0, percent, 100.0);
    entry->controlReady = true;
    entry->brightness = percent / 100.0;

    if (entry->hasPendingBrightness) {
        const double pending = entry->pendingBrightness;
        entry->hasPendingBrightness = false;
        entry->control->requestBrightness(pending);
    }
    if (entry->hasPendingColorTemp) {
        const uint pending = entry->pendingColorTemp;
        entry->hasPendingColorTemp = false;
        entry->ignoreNextColorTemp = true;
        entry->control->requestColorTemperature(pending);
    }

    emitPropertiesChanged(QVariantMap{{QStringLiteral("Brightness"), QVariant::fromValue(brightness())}});
    Q_EMIT brightnessChanged();
    updateSupportColorTemperature();
}

void TreelandDisplayBridge::onControlColorTemperature(const QString &uuid, uint32_t kelvin)
{
    MonitorEntry *entry = m_byUuid.value(uuid);
    if (!entry || !entry->control)
        return;
    if (sender() != entry->control)
        return;

    entry->controlReady = true;

    if (entry->ignoreNextColorTemp) {
        // The event is the compositor's pre-request value; our pending
        // request has already been sent and its event will follow.
        entry->ignoreNextColorTemp = false;
        updateSupportColorTemperature();
        return;
    }

    entry->colorTemp = kelvin;
    if (kelvin < kColorTempWarmThreshold && kelvin >= 1000)
        m_lastWarmTemp = kelvin;

    const bool enabled = kelvin < kColorTempWarmThreshold;
    if (enabled != m_colorTempEnabled) {
        m_colorTempEnabled = enabled;
        Q_EMIT colorTemperatureEnabledChanged();
        Q_EMIT colorTemperatureModeChanged();
        QVariantMap changed;
        changed.insert(QStringLiteral("ColorTemperatureEnabled"), m_colorTempEnabled);
        changed.insert(QStringLiteral("ColorTemperatureMode"), colorTemperatureMode());
        emitPropertiesChanged(changed);
    }
    Q_EMIT colorTemperatureManualChanged();
    QVariantMap changed;
    changed.insert(QStringLiteral("ColorTemperatureManual"), colorTemperatureManual());
    emitPropertiesChanged(changed);
    updateSupportColorTemperature();
}

void TreelandDisplayBridge::onControlResult(const QString &uuid, uint32_t result)
{
    MonitorEntry *entry = m_byUuid.value(uuid);
    if (!entry || !entry->control)
        return;
    if (sender() != entry->control)
        return;

    if (result == QtWayland::treeland_output_picture_control_v2::commit_result_invalid_output) {
        qWarning() << "dde-treeland-display: picture control invalid for" << entry->name;
        PictureControl *control = entry->control;
        entry->control = nullptr;
        entry->controlReady = false;
        control->disconnect(this);
        control->deleteLater();
        updateSupportColorTemperature();
    } else if (result == QtWayland::treeland_output_picture_control_v2::commit_result_unsupported) {
        qWarning() << "dde-treeland-display: picture control commit unsupported for" << entry->name;
    } else if (result == QtWayland::treeland_output_picture_control_v2::commit_result_failed) {
        qWarning() << "dde-treeland-display: picture control commit failed for" << entry->name;
    }
}

void TreelandDisplayBridge::updateSupportColorTemperature()
{
    bool support = false;
    for (MonitorEntry *entry : m_entries) {
        if (entry->control && entry->controlReady && !entry->control->isInvalid()) {
            support = true;
            break;
        }
    }
    if (support == m_supportColorTemp)
        return;
    m_supportColorTemp = support;
    Q_EMIT supportColorTemperatureChanged();
    emitPropertiesChanged(QVariantMap{{QStringLiteral("SupportColorTemperature"), m_supportColorTemp}});
}

void TreelandDisplayBridge::updatePrimaryFromUuid()
{
    QString name;
    if (!m_primaryUuid.isEmpty()) {
        MonitorEntry *entry = m_byUuid.value(m_primaryUuid);
        if (entry)
            name = entry->name;
    }
    if (name == m_primaryName)
        return;
    m_primaryName = name;
    Q_EMIT primaryChanged();
    emitPropertiesChanged(QVariantMap{{QStringLiteral("Primary"), m_primaryName}});
}

void TreelandDisplayBridge::onPrimaryOutputChanged(const QString &uuid)
{
    m_primaryUuid = uuid;
    updatePrimaryFromUuid();
}

void TreelandDisplayBridge::updateScreenGeometry()
{
    QVariantMap changed;
    changed.insert(QStringLiteral("ScreenWidth"), screenWidth());
    changed.insert(QStringLiteral("ScreenHeight"), screenHeight());
    emitPropertiesChanged(changed);
}

void TreelandDisplayBridge::emitPropertiesChanged(const QVariantMap &changed)
{
    QDBusMessage msg = QDBusMessage::createSignal(QString::fromLatin1(kObjectPath),
                                                 QStringLiteral("org.freedesktop.DBus.Properties"),
                                                 QStringLiteral("PropertiesChanged"));
    msg << QString::fromLatin1(kInterfaceName) << changed << QStringList();
    QDBusConnection::sessionBus().send(msg);
}

void TreelandDisplayBridge::emitMonitorPropertiesChanged(const QString &path, const QVariantMap &changed)
{
    QDBusMessage msg = QDBusMessage::createSignal(path,
                                                 QStringLiteral("org.freedesktop.DBus.Properties"),
                                                 QStringLiteral("PropertiesChanged"));
    msg << QString::fromLatin1(kMonitorInterface) << changed << QStringList();
    QDBusConnection::sessionBus().send(msg);
}

DisplayObjectPathList TreelandDisplayBridge::monitors() const
{
    DisplayObjectPathList list;
    for (MonitorEntry *entry : m_entries) {
        if (entry->dbusMonitor)
            list.append(QDBusObjectPath(entry->objectPath));
    }
    return list;
}

BrightnessMap TreelandDisplayBridge::brightness() const
{
    BrightnessMap map;
    for (MonitorEntry *entry : m_entries)
        map.insert(entry->name, entry->brightness);
    return map;
}

ushort TreelandDisplayBridge::screenWidth() const
{
    QScreen *primary = QGuiApplication::primaryScreen();
    if (!primary)
        return 0;
    return static_cast<ushort>(primary->size().width());
}

ushort TreelandDisplayBridge::screenHeight() const
{
    QScreen *primary = QGuiApplication::primaryScreen();
    if (!primary)
        return 0;
    return static_cast<ushort>(primary->size().height());
}

QString TreelandDisplayBridge::GetBuiltinMonitor()
{
    QString fallback;
    for (MonitorEntry *entry : m_entries) {
        const QString lower = entry->name.toLower();
        if (lower.startsWith(QStringLiteral("edp")) ||
            lower.startsWith(QStringLiteral("lvds")) ||
            lower.startsWith(QStringLiteral("dsi")))
            return entry->name;
        if (fallback.isEmpty())
            fallback = entry->name;
        if (entry->name == m_primaryName)
            fallback = entry->name;
    }
    return fallback;
}

uchar TreelandDisplayBridge::GetRealDisplayMode()
{
    return m_displayMode;
}

QStringList TreelandDisplayBridge::ListOutputNames()
{
    QStringList names;
    for (MonitorEntry *entry : m_entries)
        names.append(entry->name);
    return names;
}

bool TreelandDisplayBridge::CanSetBrightness(const QString &name)
{
    MonitorEntry *entry = m_byName.value(name);
    return entry && entry->dbusMonitor && entry->dbusMonitor->enabled();
}

void TreelandDisplayBridge::SetAndSaveBrightness(const QString &name, double value)
{
    MonitorEntry *entry = m_byName.value(name);
    if (!entry)
        return;
    value = qBound(0.0, value, 1.0);
    if (entry->control && entry->controlReady && !entry->control->isInvalid()) {
        entry->control->requestBrightness(value * 100.0);
        entry->brightness = value;
        emitPropertiesChanged(QVariantMap{{QStringLiteral("Brightness"), QVariant::fromValue(brightness())}});
        Q_EMIT brightnessChanged();
    } else {
        entry->pendingBrightness = value * 100.0;
        entry->hasPendingBrightness = true;
        entry->brightness = value;
        emitPropertiesChanged(QVariantMap{{QStringLiteral("Brightness"), QVariant::fromValue(brightness())}});
        Q_EMIT brightnessChanged();
    }
}

void TreelandDisplayBridge::SetBrightness(const QString &name, double value)
{
    SetAndSaveBrightness(name, value);
}

void TreelandDisplayBridge::RefreshBrightness()
{
    emitPropertiesChanged(QVariantMap{{QStringLiteral("Brightness"), QVariant::fromValue(brightness())}});
    Q_EMIT brightnessChanged();
}

void TreelandDisplayBridge::SetPrimary(const QString &name)
{
    MonitorEntry *entry = m_byName.value(name);
    if (!entry || !m_outputManager)
        return;
    m_outputManager->setPrimaryOutput(entry->uuid);
}

void TreelandDisplayBridge::SwitchMode(uchar mode, const QString &name)
{
    Q_UNUSED(name)
    if (mode >= 5)
        return;
    // Output groups (mirror / single output) are not driven from this bridge
    // yet; publish the requested mode so quick-panel menus stay responsive.
    if (m_displayMode != mode) {
        m_displayMode = mode;
        Q_EMIT displayModeChanged();
        emitPropertiesChanged(QVariantMap{{QStringLiteral("DisplayMode"), m_displayMode}});
    }
}

void TreelandDisplayBridge::applyColorTemperature(uint temp)
{
    if (temp < 1000)
        temp = 1000;
    if (temp > 20000)
        temp = 20000;
    for (MonitorEntry *entry : m_entries) {
        if (entry->control && entry->controlReady && !entry->control->isInvalid()) {
            entry->control->requestColorTemperature(temp);
        } else {
            entry->pendingColorTemp = temp;
            entry->hasPendingColorTemp = true;
        }
    }
}

void TreelandDisplayBridge::SetColorTemperature(int kelvin)
{
    if (kelvin < 1000)
        kelvin = 1000;
    if (kelvin > 20000)
        kelvin = 20000;
    applyColorTemperature(static_cast<uint>(kelvin));
    const bool enabled = static_cast<uint>(kelvin) < kColorTempWarmThreshold;
    if (enabled != m_colorTempEnabled) {
        m_colorTempEnabled = enabled;
        Q_EMIT colorTemperatureEnabledChanged();
        Q_EMIT colorTemperatureModeChanged();
        emitPropertiesChanged(QVariantMap{{QStringLiteral("ColorTemperatureEnabled"), m_colorTempEnabled},
                                         {QStringLiteral("ColorTemperatureMode"), colorTemperatureMode()}});
    }
}

void TreelandDisplayBridge::setColorTemperatureEnabled(bool enabled)
{
    m_colorTempEnabled = enabled;
    const uint temp = enabled ? m_lastWarmTemp : kNeutralColorTemp;
    applyColorTemperature(temp);
    Q_EMIT colorTemperatureEnabledChanged();
    Q_EMIT colorTemperatureModeChanged();
    emitPropertiesChanged(QVariantMap{{QStringLiteral("ColorTemperatureEnabled"), m_colorTempEnabled},
                                     {QStringLiteral("ColorTemperatureMode"), colorTemperatureMode()}});
}

void TreelandDisplayBridge::SetMethodAdjustCCT(int mode)
{
    Q_UNUSED(mode)
}

void TreelandDisplayBridge::ChangeBrightness(bool increase)
{
    Q_UNUSED(increase)
}

void TreelandDisplayBridge::Save() {}
void TreelandDisplayBridge::ApplyChanges() {}
void TreelandDisplayBridge::Reset() {}
void TreelandDisplayBridge::ResetChanges() {}
void TreelandDisplayBridge::SaveBrightness() {}
void TreelandDisplayBridge::AssociateTouch(const QString &output, const QString &touch)
{
    Q_UNUSED(output)
    Q_UNUSED(touch)
}
void TreelandDisplayBridge::AssociateTouchByUUID(const QString &uuid, const QString &touch)
{
    Q_UNUSED(uuid)
    Q_UNUSED(touch)
}
void TreelandDisplayBridge::DeleteCustomMode(const QString &id)
{
    Q_UNUSED(id)
}
void TreelandDisplayBridge::ModifyConfigName(const QString &id, const QString &name)
{
    Q_UNUSED(id)
    Q_UNUSED(name)
}

