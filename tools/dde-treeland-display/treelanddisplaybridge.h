// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QScreen>
#include <QString>
#include <QStringList>

#include "qwayland-treeland-output-manager-unstable-v2.h"
#include "qwayland-treeland-output-uuid-unstable-v1.h"

#include <QtWaylandClient/QWaylandClientExtension>

typedef QMap<QString, double> BrightnessMap;
typedef QList<QDBusObjectPath> DisplayObjectPathList;
Q_DECLARE_METATYPE(BrightnessMap)
Q_DECLARE_METATYPE(DisplayObjectPathList)

class PictureControl;

// Wraps one treeland_output_uuid_v1 object created for a QScreen's wl_output.
class UuidReceiver : public QObject, public QtWayland::treeland_output_uuid_v1
{
    Q_OBJECT
public:
    UuidReceiver(::treeland_output_uuid_v1 *object, QScreen *screen, QObject *parent = nullptr);
    ~UuidReceiver() override;

    QScreen *screen() const { return m_screen; }

Q_SIGNALS:
    void uuidReceived(QScreen *screen, const QString &uuid);

protected:
    void treeland_output_uuid_v1_uuid(const QString &uuid) override;

private:
    QPointer<QScreen> m_screen;
};

// Binds treeland_output_uuid_manager_v1 and requests uuids for QScreens.
class UuidManager : public QWaylandClientExtensionTemplate<UuidManager>, public QtWayland::treeland_output_uuid_manager_v1
{
    Q_OBJECT
public:
    explicit UuidManager(QObject *parent = nullptr);
    ~UuidManager() override;

    void requestForScreen(QScreen *screen);
    void removeScreen(QScreen *screen);
    void clearRequests();

Q_SIGNALS:
    void uuidReceived(QScreen *screen, const QString &uuid);

private:
    QHash<QScreen *, UuidReceiver *> m_receivers;
};

// Binds treeland_output_manager_v2 for primary output and picture controls.
class OutputManager : public QWaylandClientExtensionTemplate<OutputManager>, public QtWayland::treeland_output_manager_v2
{
    Q_OBJECT
public:
    explicit OutputManager(QObject *parent = nullptr);
    ~OutputManager() override;

    void setPrimaryOutput(const QString &uuid);
    ::treeland_output_picture_control_v2 *createPictureControl(const QString &uuid);

Q_SIGNALS:
    void primaryOutputChanged(const QString &uuid);
    void primaryOutputFailed(uint32_t reason);

protected:
    void treeland_output_manager_v2_primary_output(const QString &uuid) override;
    void treeland_output_manager_v2_primary_output_failed(uint32_t reason) override;
};

// Per-output brightness/color temperature control object.
class PictureControl : public QObject, public QtWayland::treeland_output_picture_control_v2
{
    Q_OBJECT
public:
    PictureControl(::treeland_output_picture_control_v2 *object, const QString &uuid, QObject *parent = nullptr);
    ~PictureControl() override;

    QString uuid() const { return m_uuid; }
    bool isInvalid() const { return m_invalid; }

    void requestBrightness(double percent);
    void requestColorTemperature(uint32_t kelvin);

Q_SIGNALS:
    void brightnessReported(const QString &uuid, double percent);
    void colorTemperatureReported(const QString &uuid, uint32_t kelvin);
    void commitResult(const QString &uuid, uint32_t result);

protected:
    void treeland_output_picture_control_v2_brightness(int32_t brightness) override;
    void treeland_output_picture_control_v2_color_temperature(uint32_t temperature) override;
    void treeland_output_picture_control_v2_result(uint32_t result) override;

private:
    QString m_uuid;
    bool m_invalid;
};

// D-Bus object exported as org.deepin.dde.Display1.Monitor.
class Display1Monitor : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.deepin.dde.Display1.Monitor")
    Q_PROPERTY(QString Name READ name NOTIFY nameChanged)
    Q_PROPERTY(QString Model READ model CONSTANT)
    Q_PROPERTY(QString Manufacturer READ manufacturer CONSTANT)
    Q_PROPERTY(bool Enabled READ enabled NOTIFY enabledChanged)
    Q_PROPERTY(uchar CurrentRotateMode READ currentRotateMode CONSTANT)
    Q_PROPERTY(bool Connected READ connected CONSTANT)
    Q_PROPERTY(short X READ x NOTIFY geometryChanged)
    Q_PROPERTY(short Y READ y NOTIFY geometryChanged)
    Q_PROPERTY(ushort Width READ width NOTIFY geometryChanged)
    Q_PROPERTY(ushort Height READ height NOTIFY geometryChanged)
    Q_PROPERTY(ushort Rotation READ rotation CONSTANT)
    Q_PROPERTY(ushort Reflect READ reflect CONSTANT)
    Q_PROPERTY(double RefreshRate READ refreshRate CONSTANT)
    Q_PROPERTY(uint MmWidth READ mmWidth CONSTANT)
    Q_PROPERTY(uint MmHeight READ mmHeight CONSTANT)
    Q_PROPERTY(QString CurrentFillMode READ currentFillMode WRITE setCurrentFillMode NOTIFY currentFillModeChanged)
    Q_PROPERTY(QStringList AvailableFillModes READ availableFillModes CONSTANT)

public:
    explicit Display1Monitor(const QString &name, QObject *parent = nullptr);

    QString name() const { return m_name; }
    QString model() const { return QStringLiteral("Treeland Output"); }
    QString manufacturer() const { return QStringLiteral("DDE"); }
    bool enabled() const { return m_enabled; }
    uchar currentRotateMode() const { return 0; }
    bool connected() const { return true; }
    short x() const { return m_x; }
    short y() const { return m_y; }
    ushort width() const { return m_width; }
    ushort height() const { return m_height; }
    ushort rotation() const { return 0; }
    ushort reflect() const { return 0; }
    double refreshRate() const { return m_refreshRate; }
    uint mmWidth() const { return m_mmWidth; }
    uint mmHeight() const { return m_mmHeight; }
    QString currentFillMode() const { return m_fillMode; }
    void setCurrentFillMode(const QString &mode);
    QStringList availableFillModes() const { return QStringList(); }

    void setName(const QString &name);
    void setEnabled(bool enabled);
    void setGeometry(short x, short y, ushort w, ushort h, double refresh, uint mmw, uint mmh);

Q_SIGNALS:
    void nameChanged();
    void enabledChanged();
    void geometryChanged();
    void currentFillModeChanged();

public Q_SLOTS:
    void Enable(bool enable);
    void SetMode(uint mode);
    void SetModeBySize(ushort w, ushort h);
    void SetPosition(short x, short y);
    void SetReflect(ushort reflect);
    void SetRotation(ushort rotation);

private:
    QString m_name;
    bool m_enabled;
    short m_x;
    short m_y;
    ushort m_width;
    ushort m_height;
    double m_refreshRate;
    uint m_mmWidth;
    uint m_mmHeight;
    QString m_fillMode;
};

// Session org.deepin.dde.Display1 bridge backed by Treeland Wayland protocols.
class TreelandDisplayBridge : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.deepin.dde.Display1")
    Q_PROPERTY(DisplayObjectPathList Monitors READ monitors NOTIFY monitorsChanged)
    Q_PROPERTY(BrightnessMap Brightness READ brightness NOTIFY brightnessChanged)
    Q_PROPERTY(QString Primary READ primary NOTIFY primaryChanged)
    Q_PROPERTY(uchar DisplayMode READ displayMode NOTIFY displayModeChanged)
    Q_PROPERTY(bool ColorTemperatureEnabled READ colorTemperatureEnabled WRITE setColorTemperatureEnabled NOTIFY colorTemperatureEnabledChanged)
    Q_PROPERTY(bool SupportColorTemperature READ supportColorTemperature NOTIFY supportColorTemperatureChanged)
    Q_PROPERTY(int ColorTemperatureMode READ colorTemperatureMode NOTIFY colorTemperatureModeChanged)
    Q_PROPERTY(int ColorTemperatureManual READ colorTemperatureManual NOTIFY colorTemperatureManualChanged)
    Q_PROPERTY(bool HasChanged READ hasChanged CONSTANT)
    Q_PROPERTY(uint MaxBacklightBrightness READ maxBacklightBrightness CONSTANT)
    Q_PROPERTY(ushort ScreenWidth READ screenWidth NOTIFY screenGeometryChanged)
    Q_PROPERTY(ushort ScreenHeight READ screenHeight NOTIFY screenGeometryChanged)
    Q_PROPERTY(QString CurrentCustomId READ currentCustomId CONSTANT)
    Q_PROPERTY(QStringList CustomIdList READ customIdList CONSTANT)

public:
    explicit TreelandDisplayBridge(QObject *parent = nullptr);
    ~TreelandDisplayBridge() override;

    DisplayObjectPathList monitors() const;
    BrightnessMap brightness() const;
    QString primary() const { return m_primaryName; }
    uchar displayMode() const { return m_displayMode; }
    bool colorTemperatureEnabled() const { return m_colorTempEnabled; }
    void setColorTemperatureEnabled(bool enabled);
    bool supportColorTemperature() const { return m_supportColorTemp; }
    int colorTemperatureMode() const { return m_colorTempEnabled ? 2 : 0; }
    int colorTemperatureManual() const { return m_lastWarmTemp; }
    bool hasChanged() const { return false; }
    uint maxBacklightBrightness() const { return 100; }
    ushort screenWidth() const;
    ushort screenHeight() const;
    QString currentCustomId() const { return QString(); }
    QStringList customIdList() const { return QStringList(); }

public Q_SLOTS:
    QString GetBuiltinMonitor();
    uchar GetRealDisplayMode();
    QStringList ListOutputNames();
    bool CanSetBrightness(const QString &name);
    void SetAndSaveBrightness(const QString &name, double value);
    void SetBrightness(const QString &name, double value);
    void RefreshBrightness();
    void SetPrimary(const QString &name);
    void SwitchMode(uchar mode, const QString &name);
    void SetColorTemperature(int kelvin);
    void SetMethodAdjustCCT(int mode);
    void ChangeBrightness(bool increase);
    void Save();
    void ApplyChanges();
    void Reset();
    void ResetChanges();
    void SaveBrightness();
    void AssociateTouch(const QString &output, const QString &touch);
    void AssociateTouchByUUID(const QString &uuid, const QString &touch);
    void DeleteCustomMode(const QString &id);
    void ModifyConfigName(const QString &id, const QString &name);

Q_SIGNALS:
    void monitorsChanged();
    void brightnessChanged();
    void primaryChanged();
    void displayModeChanged();
    void colorTemperatureEnabledChanged();
    void supportColorTemperatureChanged();
    void colorTemperatureModeChanged();
    void colorTemperatureManualChanged();
    void screenGeometryChanged();

private Q_SLOTS:
    void onUuidReceived(QScreen *screen, const QString &uuid);
    void onScreenAdded(QScreen *screen);
    void onScreenRemoved(QScreen *screen);
    void onUuidManagerActiveChanged();
    void onOutputManagerActiveChanged();
    void onPrimaryOutputChanged(const QString &uuid);
    void onControlBrightness(const QString &uuid, double percent);
    void onControlColorTemperature(const QString &uuid, uint32_t kelvin);
    void onControlResult(const QString &uuid, uint32_t result);

private:
    struct MonitorEntry {
        QString name;
        QString uuid;
        QPointer<QScreen> screen;
        Display1Monitor *dbusMonitor;
        PictureControl *control;
        QString objectPath;
        bool controlReady;
        bool ignoreNextColorTemp;
        double brightness;
        bool hasPendingBrightness;
        double pendingBrightness;
        uint colorTemp;
        bool hasPendingColorTemp;
        uint pendingColorTemp;

        MonitorEntry()
            : dbusMonitor(nullptr), control(nullptr), controlReady(false),
              ignoreNextColorTemp(false), brightness(1.0),
              hasPendingBrightness(false), pendingBrightness(0.0),
              colorTemp(6600), hasPendingColorTemp(false), pendingColorTemp(0) {}
    };

    void requestUuidsForScreens();
    void clearAllMonitors();
    MonitorEntry *createEntry(QScreen *screen, const QString &uuid);
    void removeEntry(MonitorEntry *entry);
    void createControl(MonitorEntry *entry);
    void destroyControl(MonitorEntry *entry);
    void emitPropertiesChanged(const QVariantMap &changed);
    void emitMonitorPropertiesChanged(const QString &path, const QVariantMap &changed);
    void applyColorTemperature(uint temp);
    void updateSupportColorTemperature();
    void updateScreenGeometry();
    void updatePrimaryFromUuid();

    UuidManager *m_uuidManager;
    OutputManager *m_outputManager;
    QHash<QString, MonitorEntry *> m_byUuid;
    QHash<QString, MonitorEntry *> m_byName;
    QList<MonitorEntry *> m_entries;
    int m_nextMonitorId;
    QString m_primaryUuid;
    QString m_primaryName;
    uchar m_displayMode;
    bool m_colorTempEnabled;
    bool m_supportColorTemp;
    uint m_lastWarmTemp;
};

