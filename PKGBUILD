# PcrView: embedded source, no external source downloads.
pkgname=pcrview
pkgver=1.0.0
pkgrel=1
pkgdesc='Configurable TPM PCR desktop widget for KDE Plasma 6'
arch=('x86_64' 'aarch64')
license=('GPL-3.0-only')
depends=('libplasma' 'kconfig' 'kcoreaddons' 'kirigami' 'qt6-base' 'qt6-declarative' 'tpm2-tss')
makedepends=('cmake' 'ninja' 'extra-cmake-modules' 'pkgconf')
optdepends=('systemd: systemd-analyze JSON backend')
source=()
sha256sums=()

prepare() {
  mkdir -p "$srcdir/PcrView/"{src,tests,docs,assets}
  mkdir -p "$srcdir/PcrView/package/contents/"{ui,config}

  cat > "$srcdir/PcrView/CMakeLists.txt" <<'PCRVIEW_SOURCE_0'
cmake_minimum_required(VERSION 3.22)
project(PcrView VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(ECM 6.0 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
include(KDEInstallDirs6)
include(KDECMakeSettings)
include(KDECompilerSettings NO_POLICY_SCOPE)

find_package(Qt6 6.6 REQUIRED COMPONENTS Core Concurrent)
find_package(KF6CoreAddons 6.0 REQUIRED)
# Plasma 6.3 exports KF6::ConfigCore without resolving it in PlasmaConfig.cmake.
find_package(KF6Config 6.0 REQUIRED)
find_package(Plasma 6.0 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(TSS REQUIRED IMPORTED_TARGET tss2-esys tss2-tctildr)
# find_package(Plasma) already loads its helpers using their installed path.

kcoreaddons_add_plugin(org.kde.pcrview
    SOURCES src/pcrview.cpp
    INSTALL_NAMESPACE "plasma/applets"
)
target_link_libraries(org.kde.pcrview PRIVATE
    Qt6::Core Qt6::Concurrent KF6::CoreAddons Plasma::Plasma PkgConfig::TSS
)
plasma_install_package(package org.kde.pcrview)

option(BUILD_TESTING "Build the PcrView integration tests" OFF)
if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()
PCRVIEW_SOURCE_0

  cat > "$srcdir/PcrView/src/pcrview.cpp" <<'PCRVIEW_SOURCE_1'
#include <Plasma/Applet>
#include <KPluginFactory>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>
#include <QVariant>
#include <QtConcurrent/QtConcurrentRun>
#include <tss2/tss2_esys.h>
#include <tss2/tss2_tctildr.h>

namespace {
struct Result {
    QVariantList rows;
    QString source;
    QString error;
};

Result failure(const QString &message) { return {{}, {}, message}; }

QStringList banks(const QString &bank)
{
    return bank == QStringLiteral("auto")
        ? QStringList{QStringLiteral("sha256"), QStringLiteral("sha384"), QStringLiteral("sha1")}
        : QStringList{bank};
}

int digestBytes(const QString &bank)
{
    if (bank == QStringLiteral("sha1")) return 20;
    if (bank == QStringLiteral("sha256")) return 32;
    if (bank == QStringLiteral("sha384")) return 48;
    if (bank == QStringLiteral("sha512")) return 64;
    return 0;
}

bool validDigest(const QString &value, const QString &bank)
{
    static const QRegularExpression hex(QStringLiteral("^[0-9a-fA-F]+$"));
    return digestBytes(bank) > 0 && value.size() == digestBytes(bank) * 2
        && hex.match(value).hasMatch();
}

QVariantMap row(int index, const QString &bank, const QString &value)
{
    return {{QStringLiteral("index"), index}, {QStringLiteral("bank"), bank},
            {QStringLiteral("value"), value.toLower()},
            {QStringLiteral("allZero"), !value.isEmpty() && value.count(QLatin1Char('0')) == value.size()}};
}

bool localTpmMissing()
{
    const QDir sysClass(QStringLiteral("/sys/class"));
    const QDir tpmClass(sysClass.filePath(QStringLiteral("tpm")));
    const QDir devices(QStringLiteral("/dev"));
    // An inaccessible device or an unavailable sysfs mount is not evidence of absence.
    if (!sysClass.isReadable() || !devices.isReadable() || (tpmClass.exists() && !tpmClass.isReadable()))
        return false;

    const auto entries = QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot;
    return tpmClass.entryList({QStringLiteral("tpm[0-9]*")}, entries).isEmpty()
        && devices.entryList({QStringLiteral("tpm[0-9]*"), QStringLiteral("tpmrm[0-9]*")}, entries).isEmpty();
}

Result readSysfs(const QList<int> &indices, const QString &bank, const QString &root)
{
    QString diagnostic;
    for (const QString &candidate : banks(bank)) {
        Result result;
        bool complete = true;
        for (int index : indices) {
            const QString path = root + QStringLiteral("/pcr-%1/%2").arg(candidate).arg(index);
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) {
                diagnostic = QStringLiteral("%1: %2").arg(path, file.errorString());
                complete = false;
                break;
            }
            const QString value = QString::fromLatin1(file.read(4096)).trimmed();
            if (!validDigest(value, candidate)) {
                diagnostic = QStringLiteral("Invalid PCR digest in %1").arg(path);
                complete = false;
                break;
            }
            result.rows.append(row(index, candidate, value));
        }
        if (complete) {
            result.source = QStringLiteral("Linux TPM sysfs · %1").arg(candidate);
            return result;
        }
    }
    return failure(QStringLiteral("sysfs: %1").arg(diagnostic));
}

TPMI_ALG_HASH algorithm(const QString &bank)
{
    if (bank == QStringLiteral("sha1")) return TPM2_ALG_SHA1;
    if (bank == QStringLiteral("sha256")) return TPM2_ALG_SHA256;
    if (bank == QStringLiteral("sha384")) return TPM2_ALG_SHA384;
    return TPM2_ALG_SHA512;
}

struct TpmContext {
    TSS2_TCTI_CONTEXT *tcti = nullptr;
    ESYS_CONTEXT *esys = nullptr;
    ~TpmContext()
    {
        if (esys) Esys_Finalize(&esys);
        if (tcti) Tss2_TctiLdr_Finalize(&tcti);
    }
};

Result readTss(const QList<int> &indices, const QString &bank, const QString &transport)
{
    TpmContext context;
    const QByteArray configuration = transport.toUtf8();
    TSS2_RC rc = Tss2_TctiLdr_Initialize(configuration.constData(), &context.tcti);
    if (rc != TSS2_RC_SUCCESS)
        return failure(QStringLiteral("TPM2-TSS transport initialization failed (0x%1). "
                                      "Check the TCTI setting and TPM device permissions.")
                           .arg(QString::number(rc, 16)));
    rc = Esys_Initialize(&context.esys, context.tcti, nullptr);
    if (rc != TSS2_RC_SUCCESS)
        return failure(QStringLiteral("Esys_Initialize failed (0x%1)").arg(QString::number(rc, 16)));
    rc = Esys_SetTimeout(context.esys, 2000);
    if (rc != TSS2_RC_SUCCESS)
        return failure(QStringLiteral("Esys_SetTimeout failed (0x%1)").arg(QString::number(rc, 16)));

    QString diagnostic;
    for (const QString &candidate : banks(bank)) {
        Result result;
        bool complete = true;
        bool haveCounter = false;
        UINT32 previousCounter = 0;
        for (int index : indices) {
            TPML_PCR_SELECTION requested{};
            requested.count = 1;
            requested.pcrSelections[0].hash = algorithm(candidate);
            requested.pcrSelections[0].sizeofSelect = 3;
            requested.pcrSelections[0].pcrSelect[index / 8] = static_cast<BYTE>(1u << (index % 8));
            UINT32 counter = 0;
            TPML_PCR_SELECTION *selected = nullptr;
            TPML_DIGEST *values = nullptr;
            rc = Esys_PCR_Read(context.esys, ESYS_TR_NONE, ESYS_TR_NONE, ESYS_TR_NONE,
                               &requested, &counter, &selected, &values);
            const bool valid = rc == TSS2_RC_SUCCESS && selected && values
                && selected->count == 1
                && selected->pcrSelections[0].hash == algorithm(candidate)
                && selected->pcrSelections[0].sizeofSelect > index / 8
                && (selected->pcrSelections[0].pcrSelect[index / 8] & (1u << (index % 8)))
                && values->count == 1 && values->digests[0].size == digestBytes(candidate);
            QString value;
            if (valid)
                value = QString::fromLatin1(QByteArray(
                    reinterpret_cast<const char *>(values->digests[0].buffer),
                    values->digests[0].size).toHex());
            if (selected) Esys_Free(selected);
            if (values) Esys_Free(values);
            if (!valid) {
                diagnostic = QStringLiteral("Cannot read PCR %1 from %2 (0x%3); the bank may be unavailable.")
                                 .arg(index).arg(candidate).arg(QString::number(rc, 16));
                complete = false;
                break;
            }
            if (haveCounter && counter != previousCounter)
                return failure(QStringLiteral("PCRs changed during the read. Refresh again."));
            previousCounter = counter;
            haveCounter = true;
            result.rows.append(row(index, candidate, value));
        }
        if (complete) {
            result.source = QStringLiteral("TPM2-TSS ESAPI · %1").arg(candidate);
            return result;
        }
    }
    return failure(QStringLiteral("TPM2-TSS: %1").arg(diagnostic));
}

Result readSystemd(const QList<int> &indices, const QString &bank, const QString &executable)
{
    QProcess process;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    environment.insert(QStringLiteral("SYSTEMD_COLORS"), QStringLiteral("0"));
    process.setProcessEnvironment(environment);
    QStringList arguments{QStringLiteral("--json=short"), QStringLiteral("--no-pager"), QStringLiteral("pcrs")};
    for (int index : indices) arguments.append(QString::number(index));
    process.start(executable, arguments, QIODevice::ReadOnly);
    if (!process.waitForStarted(1500))
        return failure(QStringLiteral("Cannot start systemd-analyze: %1").arg(process.errorString()));
    if (!process.waitForFinished(4000)) {
        process.kill();
        process.waitForFinished(1000);
        return failure(QStringLiteral("systemd-analyze timed out."));
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return failure(QStringLiteral("systemd-analyze failed: %1")
            .arg(QString::fromLocal8Bit(process.readAllStandardError()).trimmed().left(1024)));
    QJsonParseError parseError;
    const auto document = QJsonDocument::fromJson(process.readAllStandardOutput(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isArray())
        return failure(QStringLiteral("Unsupported systemd JSON output. Use sysfs or TPM2-TSS."));
    QMap<int, QJsonObject> records;
    for (const auto &entry : document.array()) {
        const auto object = entry.toObject();
        const auto number = object.value(QStringLiteral("nr"));
        if (number.isDouble()) {
            const int index = number.toInt(-1);
            if (index >= 0 && index <= 23) records.insert(index, object);
        }
    }
    for (const QString &candidate : banks(bank)) {
        Result result;
        bool complete = true;
        for (int index : indices) {
            const QString value = records.value(index).value(candidate).toString();
            if (!validDigest(value, candidate)) { complete = false; break; }
            result.rows.append(row(index, candidate, value));
        }
        if (complete) {
            result.source = QStringLiteral("systemd-analyze JSON · %1").arg(candidate);
            return result;
        }
    }
    return failure(QStringLiteral("systemd-analyze did not provide the selected PCRs and bank. "
                                  "It chooses its own bank; use sysfs or TPM2-TSS for explicit bank selection."));
}

Result readPcrs(const QVariantMap &options)
{
    const QString selection = options.value(QStringLiteral("selection"), QStringLiteral("7")).toString();
    const QStringList tokens = selection.split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
    if (tokens.isEmpty()) return failure(QStringLiteral("Select at least one PCR from 0 through 23."));
    QList<int> indices;
    QSet<int> seen;
    static const QRegularExpression number(QStringLiteral("^[0-9]+$"));
    for (const auto &token : tokens) {
        bool ok = false;
        const int index = token.toInt(&ok);
        if (!ok || !number.match(token).hasMatch() || index < 0 || index > 23)
            return failure(QStringLiteral("Enter PCR numbers from 0 through 23, separated by commas or spaces."));
        if (!seen.contains(index)) { seen.insert(index); indices.append(index); }
    }
    const QString bank = options.value(QStringLiteral("bank"), QStringLiteral("auto")).toString();
    if (bank != QStringLiteral("auto") && digestBytes(bank) == 0)
        return failure(QStringLiteral("Unsupported PCR bank."));
    const QString backend = options.value(QStringLiteral("backend"), QStringLiteral("auto")).toString();
    const QString defaultRoot = QStringLiteral("/sys/class/tpm/tpm0");
    const QString defaultTransport = QStringLiteral("device:/dev/tpmrm0");
    const QString defaultExecutable = QStringLiteral("systemd-analyze");
    const QString root = options.value(QStringLiteral("sysfsRoot"), defaultRoot).toString();
    const QString transport = options.value(QStringLiteral("tcti"), defaultTransport).toString();
    const QString executable = options.value(QStringLiteral("executable"), defaultExecutable).toString();
    const bool localSysfs = QDir::cleanPath(root).startsWith(QStringLiteral("/sys/class/tpm/"));
    const bool localTransport = transport.startsWith(QStringLiteral("device:/dev/tpm"));
    const bool usesLocalTpm = (backend == QStringLiteral("sysfs") && localSysfs)
        || (backend == QStringLiteral("tss") && localTransport)
        || (backend == QStringLiteral("systemd") && QFileInfo(executable).fileName() == defaultExecutable)
        || (backend == QStringLiteral("auto") && localSysfs && localTransport);
    if (usesLocalTpm && localTpmMissing())
        return failure(QCoreApplication::translate("PcrView", "TPM not found. PcrView cannot display PCR values without a TPM."));

    if (backend == QStringLiteral("systemd")) return readSystemd(indices, bank, executable);
    if (backend == QStringLiteral("sysfs")) return readSysfs(indices, bank, root);
    if (backend == QStringLiteral("tss")) return readTss(indices, bank, transport);
    if (backend != QStringLiteral("auto")) return failure(QStringLiteral("Unknown PCR backend."));
    const Result sysfs = readSysfs(indices, bank, root);
    if (sysfs.error.isEmpty()) return sysfs;
    Result tss = readTss(indices, bank, transport);
    if (!tss.error.isEmpty()) tss.error = sysfs.error + QLatin1Char('\n') + tss.error;
    return tss;
}
} // namespace

class PcrView final : public Plasma::Applet
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap pcrSettings READ settings WRITE setSettings NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList pcrRows READ rows NOTIFY pcrChanged)
    Q_PROPERTY(QString pcrError READ error NOTIFY pcrChanged)
    Q_PROPERTY(QString pcrSource READ source NOTIFY pcrChanged)
    Q_PROPERTY(QString pcrUpdated READ updated NOTIFY pcrChanged)
    Q_PROPERTY(bool pcrBusy READ busy NOTIFY pcrChanged)
public:
    PcrView(QObject *parent, const KPluginMetaData &metadata, const QVariantList &args)
        : Plasma::Applet(parent, metadata, args)
    {
        connect(&m_timer, &QTimer::timeout, this, &PcrView::refreshPcrs);
        connect(&m_watcher, &QFutureWatcher<Result>::finished, this, [this] {
            if (m_runningGeneration != m_generation) { refreshPcrs(); return; }
            const Result result = m_watcher.result();
            m_rows = result.error.isEmpty() ? result.rows : QVariantList{};
            m_source = result.source;
            m_error = result.error;
            m_updated = result.error.isEmpty() ? QDateTime::currentDateTime().toString(Qt::ISODate) : QString{};
            m_busy = false;
            Q_EMIT pcrChanged();
        });
    }
    QVariantMap settings() const { return m_settings; }
    QVariantList rows() const { return m_rows; }
    QString error() const { return m_error; }
    QString source() const { return m_source; }
    QString updated() const { return m_updated; }
    bool busy() const { return m_busy; }
    void setSettings(const QVariantMap &settings)
    {
        if (m_settings == settings) return;
        m_settings = settings;
        ++m_generation;
        m_rows.clear(); m_error.clear(); m_source.clear(); m_updated.clear();
        const int seconds = settings.value(QStringLiteral("refreshSeconds"), 30).toInt();
        if (seconds > 0) m_timer.start(qBound(5, seconds, 86400) * 1000);
        else m_timer.stop();
        Q_EMIT settingsChanged();
        Q_EMIT pcrChanged();
        QTimer::singleShot(0, this, &PcrView::refreshPcrs);
    }
    Q_INVOKABLE void refreshPcrs()
    {
        if (m_watcher.isRunning()) return;
        m_runningGeneration = m_generation;
        m_busy = true;
        Q_EMIT pcrChanged();
        m_watcher.setFuture(QtConcurrent::run([options = m_settings] { return readPcrs(options); }));
    }
Q_SIGNALS:
    void settingsChanged();
    void pcrChanged();
private:
    QVariantMap m_settings;
    QVariantList m_rows;
    QString m_error, m_source, m_updated;
    bool m_busy = false;
    quint64 m_generation = 0, m_runningGeneration = 0;
    QTimer m_timer;
    QFutureWatcher<Result> m_watcher;
};

K_PLUGIN_CLASS_WITH_JSON(PcrView, "../package/metadata.json")
#include "pcrview.moc"
PCRVIEW_SOURCE_1

  cat > "$srcdir/PcrView/package/metadata.json" <<'PCRVIEW_SOURCE_2'
{
    "KPackageStructure": "Plasma/Applet",
    "KPlugin": {
        "Id": "org.kde.pcrview",
        "Name": "PcrView",
        "Description": "Display configurable TPM PCR values on the desktop",
        "Icon": "security-high",
        "Category": "System Information",
        "Version": "1.0.0",
        "License": "GPL-3.0-only"
    },
    "X-Plasma-API-Minimum-Version": "6.0",
    "X-Plasma-MainScript": "ui/main.qml"
}
PCRVIEW_SOURCE_2

  cat > "$srcdir/PcrView/package/contents/config/main.xml" <<'PCRVIEW_SOURCE_3'
<?xml version="1.0" encoding="UTF-8"?>
<kcfg xmlns="http://www.kde.org/standards/kcfg/1.0"
      xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance"
      xsi:schemaLocation="http://www.kde.org/standards/kcfg/1.0 http://www.kde.org/standards/kcfg/1.0/kcfg.xsd">
  <kcfgfile name=""/>
  <group name="General">
    <entry name="selection" type="String"><default>7</default></entry>
    <entry name="bank" type="String"><default>auto</default></entry>
    <entry name="backend" type="String"><default>auto</default></entry>
    <entry name="valueLength" type="Int"><default>16</default></entry>
    <entry name="truncateMode" type="String"><default>prefix</default></entry>
    <entry name="label" type="String"><default>PCR</default></entry>
    <entry name="iconName" type="String"><default>security-high</default></entry>
    <entry name="refreshSeconds" type="Int"><default>30</default></entry>
    <entry name="sysfsRoot" type="String"><default>/sys/class/tpm/tpm0</default></entry>
    <entry name="tcti" type="String"><default>device:/dev/tpmrm0</default></entry>
    <entry name="executable" type="String"><default>systemd-analyze</default></entry>
  </group>
</kcfg>
PCRVIEW_SOURCE_3

  cat > "$srcdir/PcrView/package/contents/config/config.qml" <<'PCRVIEW_SOURCE_4'
import org.kde.plasma.configuration

ConfigModel {
    ConfigCategory {
        name: i18n("General")
        icon: "preferences-system"
        source: "configGeneral.qml"
    }
}
PCRVIEW_SOURCE_4

  cat > "$srcdir/PcrView/package/contents/ui/main.qml" <<'PCRVIEW_SOURCE_5'
import QtQuick
import QtQuick.Layouts
import org.kde.kirigami as Kirigami
import org.kde.plasma.components as PC3
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.plasmoid

PlasmoidItem {
    id: root
    readonly property bool darkBackground: Kirigami.Theme.backgroundColor.hslLightness < 0.5
    readonly property color errorColor: darkBackground ? "#ff7770" : "#bc2825"
    readonly property color warningColor: darkBackground ? "#ff9c43" : "#a95100"
    Plasmoid.icon: Plasmoid.configuration.iconName
    preferredRepresentation: fullRepresentation
    Layout.minimumWidth: Kirigami.Units.gridUnit * 16
    Layout.preferredWidth: Kirigami.Units.gridUnit * 24
    Layout.preferredHeight: fullRepresentationItem?.implicitHeight ?? Kirigami.Units.gridUnit
    toolTipMainText: "PcrView"
    toolTipSubText: {
        if (Plasmoid.pcrError.length > 0) return Plasmoid.pcrError
        let lines = []
        for (const record of Plasmoid.pcrRows)
            lines.push("PCR " + record.index + " (" + record.bank + "): " + record.value)
        if (Plasmoid.pcrUpdated.length > 0)
            lines.push(i18n("Updated: %1", Plasmoid.pcrUpdated))
        return lines.join("\n")
    }
    Plasmoid.contextualActions: [
        PlasmaCore.Action {
            text: i18n("Refresh")
            icon.name: "view-refresh"
            enabled: !Plasmoid.pcrBusy
            onTriggered: Plasmoid.refreshPcrs()
        }
    ]
    Binding {
        target: Plasmoid
        property: "pcrSettings"
        value: ({
            selection: Plasmoid.configuration.selection,
            bank: Plasmoid.configuration.bank,
            backend: Plasmoid.configuration.backend,
            refreshSeconds: Plasmoid.configuration.refreshSeconds,
            sysfsRoot: Plasmoid.configuration.sysfsRoot,
            tcti: Plasmoid.configuration.tcti,
            executable: Plasmoid.configuration.executable
        })
    }
    function shorten(input) {
        const value = String(input)
        const count = Math.max(0, Plasmoid.configuration.valueLength)
        if (count === 0 || value.length <= count) return value
        switch (Plasmoid.configuration.truncateMode) {
        case "suffix": return "…" + value.slice(-count)
        case "middle": {
            const left = Math.ceil(count / 2)
            const right = Math.floor(count / 2)
            return value.slice(0, left) + "…" + (right > 0 ? value.slice(-right) : "")
        }
        default: return value.slice(0, count) + "…"
        }
    }
    fullRepresentation: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing
        Repeater {
            model: Plasmoid.pcrRows
            delegate: ColumnLayout {
                required property var modelData
                Layout.fillWidth: true
                spacing: Kirigami.Units.smallSpacing

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing
                    Kirigami.Icon {
                        source: Plasmoid.configuration.iconName
                        Layout.preferredWidth: Kirigami.Units.iconSizes.small
                        Layout.preferredHeight: Kirigami.Units.iconSizes.small
                    }
                    PC3.Label {
                        text: (Plasmoid.configuration.label.length > 0
                               ? Plasmoid.configuration.label + " " : "") + modelData.index
                        textFormat: Text.PlainText
                    }
                    PC3.Label {
                        Layout.fillWidth: true
                        objectName: "pcrDigest"
                        text: root.shorten(modelData.value)
                        color: modelData.allZero ? root.warningColor : Kirigami.Theme.textColor
                        textFormat: Text.PlainText
                        font.family: "monospace"
                        elide: Text.ElideRight
                    }
                }

                PC3.Label {
                    objectName: "emptyPcrWarning"
                    Layout.fillWidth: true
                    visible: modelData.allZero
                    color: root.warningColor
                    linkColor: color
                    textFormat: Text.StyledText
                    wrapMode: Text.WordWrap
                    text: (modelData.index <= 7 ? i18n("Security warning: A boot measurement may be missing.")
                                                : i18n("Security note: An all-zero digest can be normal for an unused PCR."))
                          + ' <a href="https://fwupd.github.io/libfwupdplugin/hsi.html#empty-pcr-in-tpm"><u>'
                          + i18n("Read fwupd’s guidance on empty PCRs") + '</u></a>'
                    onLinkActivated: link => Qt.openUrlExternally(link)
                }
            }
        }
        PC3.Label {
            Layout.fillWidth: true
            objectName: "pcrErrorMessage"
            visible: Plasmoid.pcrError.length > 0
            text: Plasmoid.pcrError
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: root.errorColor
        }
        PC3.Label {
            Layout.fillWidth: true
            visible: Plasmoid.pcrError.length === 0 && (Plasmoid.pcrBusy || Plasmoid.pcrSource.length > 0)
            text: Plasmoid.pcrBusy ? i18n("Reading PCRs…") : Plasmoid.pcrSource
            textFormat: Text.PlainText
            font.pointSize: Kirigami.Theme.smallFont.pointSize
            elide: Text.ElideRight
        }
    }
}
PCRVIEW_SOURCE_5

  cat > "$srcdir/PcrView/package/contents/ui/configGeneral.qml" <<'PCRVIEW_SOURCE_6'
import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami

Kirigami.FormLayout {
    id: form
    property alias cfg_selection: selection.text
    property string cfg_bank: "auto"
    property string cfg_backend: "auto"
    property alias cfg_valueLength: valueLength.value
    property string cfg_truncateMode: "prefix"
    property alias cfg_label: displayLabel.text
    property alias cfg_iconName: iconName.text
    property alias cfg_refreshSeconds: refreshSeconds.value
    property alias cfg_sysfsRoot: sysfsRoot.text
    property alias cfg_tcti: tcti.text
    property alias cfg_executable: executable.text
    QQC2.TextField {
        id: selection
        Kirigami.FormData.label: i18n("PCRs (0–23):")
        placeholderText: "0, 2, 7, 11"
    }
    QQC2.ComboBox {
        Kirigami.FormData.label: i18n("Bank:")
        model: ["auto", "sha256", "sha384", "sha512", "sha1"]
        currentIndex: Math.max(0, model.indexOf(form.cfg_bank))
        onActivated: function(index) { form.cfg_bank = model[index] }
    }
    QQC2.ComboBox {
        Kirigami.FormData.label: i18n("Backend:")
        textRole: "name"
        model: [
            {name: i18n("Automatic: sysfs, then TPM2-TSS"), value: "auto"},
            {name: i18n("Linux TPM sysfs"), value: "sysfs"},
            {name: i18n("TPM2-TSS public API"), value: "tss"},
            {name: i18n("systemd-analyze JSON"), value: "systemd"}
        ]
        currentIndex: Math.max(0, model.findIndex(entry => entry.value === form.cfg_backend))
        onActivated: function(index) { form.cfg_backend = model[index].value }
    }
    QQC2.SpinBox {
        id: valueLength
        Kirigami.FormData.label: i18n("Visible hex characters (0 = full):")
        from: 0; to: 128; editable: true
    }
    QQC2.ComboBox {
        Kirigami.FormData.label: i18n("Truncation:")
        textRole: "name"
        model: [
            {name: i18n("Keep beginning"), value: "prefix"},
            {name: i18n("Keep end"), value: "suffix"},
            {name: i18n("Keep beginning and end"), value: "middle"}
        ]
        currentIndex: Math.max(0, model.findIndex(entry => entry.value === form.cfg_truncateMode))
        onActivated: function(index) { form.cfg_truncateMode = model[index].value }
    }
    QQC2.TextField { id: displayLabel; Kirigami.FormData.label: i18n("Label before PCR number:") }
    QQC2.TextField {
        id: iconName
        Kirigami.FormData.label: i18n("Theme icon name:")
        placeholderText: "security-high"
    }
    QQC2.SpinBox {
        id: refreshSeconds
        Kirigami.FormData.label: i18n("Refresh seconds (0 = manual):")
        from: 0; to: 86400; stepSize: 5; editable: true
    }
    QQC2.TextField {
        id: sysfsRoot
        Kirigami.FormData.label: i18n("TPM sysfs directory:")
        placeholderText: "/sys/class/tpm/tpm0"
    }
    QQC2.TextField {
        id: tcti
        Kirigami.FormData.label: i18n("TPM2-TSS TCTI:")
        placeholderText: "device:/dev/tpmrm0"
    }
    QQC2.TextField {
        id: executable
        Kirigami.FormData.label: i18n("systemd-analyze executable:")
        placeholderText: "systemd-analyze"
    }
}
PCRVIEW_SOURCE_6

  cat > "$srcdir/PcrView/tests/CMakeLists.txt" <<'PCRVIEW_SOURCE_7'
find_package(Qt6 6.6 REQUIRED COMPONENTS Test Widgets Quick)
find_package(KF6Config 6.0 REQUIRED)
find_package(PlasmaQuick 6.0 REQUIRED)

add_executable(tst_pcrview tst_pcrview.cpp)
target_link_libraries(tst_pcrview PRIVATE
    Qt6::Test Qt6::Widgets Qt6::Quick
    Plasma::Plasma Plasma::PlasmaQuick KF6::ConfigQml
)
add_dependencies(tst_pcrview org.kde.pcrview)

# Exercise the actual package and compiled applet without installing into /usr.
file(COPY "${PROJECT_SOURCE_DIR}/package/"
     DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/data/plasma/plasmoids/org.kde.pcrview")

add_test(NAME pcrview-integration COMMAND tst_pcrview)
set_tests_properties(pcrview-integration PROPERTIES
    TIMEOUT 30
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_PLUGIN_PATH=${CMAKE_BINARY_DIR}/bin;XDG_DATA_DIRS=${CMAKE_CURRENT_BINARY_DIR}/data:/usr/share"
)
PCRVIEW_SOURCE_7

  cat > "$srcdir/PcrView/tests/tst_pcrview.cpp" <<'PCRVIEW_SOURCE_8'
#include <QAction>
#include <QColor>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QQuickItem>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <KConfigPropertyMap>
#include <KPluginMetaData>
#include <Plasma/Applet>
#include <Plasma/Containment>
#include <Plasma/Corona>
#include <Plasma/PluginLoader>
#include <PlasmaQuick/AppletQuickItem>
#include <memory>

class TestCorona final : public Plasma::Corona
{
    QRect screenGeometry(uint) const override { return QRect(0, 0, 800, 600); }
};

class PcrViewTest : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_fixture;
    std::unique_ptr<TestCorona> m_corona;
    std::unique_ptr<Plasma::Containment> m_containment;
    std::unique_ptr<Plasma::Applet> m_applet;
    QPointer<PlasmaQuick::AppletQuickItem> m_item;
    QUrl m_openedUrl;

    QString fixturePath() const
    {
        return m_fixture.filePath(QStringLiteral("pcr-sha256/7"));
    }

    bool writeDigest(char value)
    {
        QFile file(fixturePath());
        return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
            && file.write(QByteArray(64, value) + '\n') == 65;
    }

    QVariantList rows() const
    {
        return m_applet->property("pcrRows").toList();
    }

    bool busy() const
    {
        return m_applet->property("pcrBusy").toBool();
    }

    static QQuickItem *findItem(QQuickItem *parent, const QString &name)
    {
        if (!parent) return nullptr;
        if (parent->objectName() == name) return parent;
        for (auto *child : parent->childItems()) {
            if (auto *match = findItem(child, name)) return match;
        }
        return nullptr;
    }

    QQuickItem *widgetItem(const QString &name) const
    {
        return findItem(m_item->fullRepresentationItem(), name);
    }

private Q_SLOTS:
    void captureOpenedUrl(const QUrl &url) { m_openedUrl = url; }

    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(m_fixture.isValid());
        QVERIFY(QDir().mkpath(m_fixture.filePath(QStringLiteral("pcr-sha256"))));
    }

    void init()
    {
        QVERIFY(writeDigest('a'));
        m_corona = std::make_unique<TestCorona>();
        m_containment = std::make_unique<Plasma::Containment>(
            m_corona.get(), KPluginMetaData(), QVariantList{});
        m_applet = std::unique_ptr<Plasma::Applet>(
            Plasma::PluginLoader::self()->loadApplet(QStringLiteral("org.kde.pcrview")));
        QVERIFY(m_applet);
        m_applet->setParent(m_containment.get());
        QCOMPARE(m_applet->containment(), m_containment.get());
        QCOMPARE(m_applet->pluginName(), QStringLiteral("org.kde.pcrview"));
        QVERIFY(m_applet->metaObject()->indexOfProperty("pcrRows") >= 0);

        auto *configuration = m_applet->configuration();
        QVERIFY(configuration);
        configuration->insert(QStringLiteral("selection"), QStringLiteral("7"));
        configuration->insert(QStringLiteral("bank"), QStringLiteral("sha256"));
        configuration->insert(QStringLiteral("backend"), QStringLiteral("sysfs"));
        configuration->insert(QStringLiteral("sysfsRoot"), m_fixture.path());
        configuration->insert(QStringLiteral("refreshSeconds"), 0);

        m_item = PlasmaQuick::AppletQuickItem::itemForApplet(m_applet.get());
        QVERIFY2(m_item, qPrintable(m_applet->launchErrorMessage()));
        m_item->setSize(QSizeF(400, 100));
        QTRY_VERIFY_WITH_TIMEOUT(m_applet->launchErrorMessage().isEmpty(), 5000);
        QTRY_COMPARE_WITH_TIMEOUT(rows().size(), 1, 5000);
        QTRY_VERIFY(!busy());
        QCOMPARE(rows().first().toMap().value(QStringLiteral("value")).toString(),
                 QString(64, QLatin1Char('a')));
        QTRY_COMPARE(m_applet->contextualActions().size(), 1);
    }

    void cleanup()
    {
        m_applet.reset();
        m_containment.reset();
        m_corona.reset();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    }

    void refreshIsInContextMenu()
    {
        auto *action = m_applet->contextualActions().first();
        QCOMPARE(action->text(), QStringLiteral("Refresh"));
        QVERIFY(action->isEnabled());

        QTRY_VERIFY(m_item->fullRepresentationItem());
        auto *representation = m_item->fullRepresentationItem();
        // The action exists on the applet; there is no on-desktop Refresh control.
        for (auto *object : representation->findChildren<QObject *>()) {
            if (qobject_cast<QQuickItem *>(object))
                QVERIFY(object->property("text").toString() != QStringLiteral("Refresh"));
        }
    }

    void contextActionRefreshesAndDisablesWhileReading()
    {
        auto *action = m_applet->contextualActions().first();
        QVERIFY(writeDigest('b'));
        QTest::qWait(50);
        QCOMPARE(rows().first().toMap().value(QStringLiteral("value")).toString(),
                 QString(64, QLatin1Char('a')));

        action->trigger();
        QVERIFY(busy());
        QVERIFY(!action->isEnabled());
        QTRY_VERIFY(!busy());
        QTRY_VERIFY(action->isEnabled());
        QCOMPARE(rows().first().toMap().value(QStringLiteral("value")).toString(),
                 QString(64, QLatin1Char('b')));
        QVERIFY(m_applet->property("pcrError").toString().isEmpty());
    }

    void contextActionRecoversFromReadFailure()
    {
        auto *action = m_applet->contextualActions().first();
        QVERIFY(QFile::remove(fixturePath()));
        action->trigger();
        QTRY_VERIFY(!busy());
        QVERIFY(rows().isEmpty());
        QVERIFY(m_applet->property("pcrError").toString().startsWith(QStringLiteral("sysfs:")));
        QTRY_VERIFY(action->isEnabled());

        QVERIFY(writeDigest('c'));
        action->trigger();
        QTRY_VERIFY(!busy());
        QCOMPARE(rows().size(), 1);
        QCOMPARE(rows().first().toMap().value(QStringLiteral("value")).toString(),
                 QString(64, QLatin1Char('c')));
        QVERIFY(m_applet->property("pcrError").toString().isEmpty());
        QTRY_VERIFY(action->isEnabled());
    }

    void missingTpmReplacesPcrRowsAndPreservesSettings_data()
    {
        QTest::addColumn<QString>("backend");
        for (const auto *backend : {"auto", "sysfs", "tss", "systemd"})
            QTest::newRow(backend) << QString::fromLatin1(backend);
    }

    void missingTpmReplacesPcrRowsAndPreservesSettings()
    {
        const auto entries = QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot;
        if (!QDir(QStringLiteral("/sys/class/tpm")).entryList({QStringLiteral("tpm[0-9]*")}, entries).isEmpty()
            || !QDir(QStringLiteral("/dev")).entryList({QStringLiteral("tpm[0-9]*"), QStringLiteral("tpmrm[0-9]*")}, entries).isEmpty())
            QSKIP("This test needs a host or container without a local TPM.");

        QFETCH(QString, backend);
        auto *configuration = m_applet->configuration();
        const QString root = QStringLiteral("/sys/class/tpm/tpm0");
        configuration->insert(QStringLiteral("sysfsRoot"), root);
        configuration->insert(QStringLiteral("backend"), backend);
        configuration->insert(QStringLiteral("label"), QStringLiteral("Boot PCR"));
        configuration->insert(QStringLiteral("valueLength"), 12);
        QTRY_VERIFY(m_applet->property("pcrError").toString().startsWith(QStringLiteral("TPM not found.")));
        QVERIFY(rows().isEmpty());
        QVERIFY(!widgetItem(QStringLiteral("pcrDigest")));
        auto *message = widgetItem(QStringLiteral("pcrErrorMessage"));
        QVERIFY(message && message->isVisible());
        QCOMPARE(message->property("text"), m_applet->property("pcrError"));
        const auto color = message->property("color").value<QColor>();
        QVERIFY(color.isValid() && color.red() > color.green() && color.red() > color.blue());
        QCOMPARE(configuration->value(QStringLiteral("selection")).toString(), QStringLiteral("7"));
        QCOMPARE(configuration->value(QStringLiteral("backend")).toString(), backend);
        QCOMPARE(configuration->value(QStringLiteral("sysfsRoot")).toString(), root);
        QCOMPARE(configuration->value(QStringLiteral("label")).toString(), QStringLiteral("Boot PCR"));
        QCOMPARE(configuration->value(QStringLiteral("valueLength")).toInt(), 12);

        configuration->insert(QStringLiteral("backend"), QStringLiteral("sysfs"));
        configuration->insert(QStringLiteral("sysfsRoot"), m_fixture.path());
        QTRY_COMPARE(rows().size(), 1);
        QVERIFY(!message->isVisible());
    }

    void zeroDigestShowsWarningAndLink()
    {
        const QString digestName = QStringLiteral("pcrDigest");
        const QString warningName = QStringLiteral("emptyPcrWarning");
        QTRY_VERIFY(widgetItem(digestName));
        const auto normalColor = widgetItem(digestName)->property("color").value<QColor>();

        QVERIFY(writeDigest('0'));
        m_applet->contextualActions().first()->trigger();
        QTRY_VERIFY(!busy());
        auto *digest = widgetItem(digestName);
        auto *warning = widgetItem(warningName);
        QVERIFY(digest && warning && warning->isVisible());
        QVERIFY(digest->mapToItem(warning->parentItem(), QPointF()).y() < warning->y());
        const auto warningColor = warning->property("color").value<QColor>();
        QVERIFY(warningColor.isValid() && warningColor != normalColor);
        QVERIFY(warningColor.red() > warningColor.green() && warningColor.green() > warningColor.blue());
        QCOMPARE(digest->property("color").value<QColor>(), warningColor);
        const QString warningText = warning->property("text").toString();
        QVERIFY(warningText.contains(QStringLiteral("Security warning")));
        const QString fwupdUrl = QStringLiteral("https://fwupd.github.io/libfwupdplugin/hsi.html#empty-pcr-in-tpm");
        QVERIFY(warningText.contains(QStringLiteral("href=\"%1\"><u>").arg(fwupdUrl)));
        QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "captureOpenedUrl");
        const bool activated = QMetaObject::invokeMethod(warning, "linkActivated", Q_ARG(QString, fwupdUrl));
        QDesktopServices::unsetUrlHandler(QStringLiteral("https"));
        QVERIFY(activated);
        QCOMPARE(m_openedUrl, QUrl(fwupdUrl));

        // The visible prefix can still be all zeros even when the full digest isn't.
        {
            QFile file(fixturePath());
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            QCOMPARE(file.write(QByteArray(63, '0') + "1\n"), 65);
        }
        m_applet->contextualActions().first()->trigger();
        QTRY_VERIFY(!busy());
        QVERIFY(rows().first().toMap().value(QStringLiteral("value")).toString().endsWith(QLatin1Char('1')));
        QVERIFY(!widgetItem(warningName)->isVisible());
        QCOMPARE(widgetItem(digestName)->property("color").value<QColor>(), normalColor);
    }
};

QTEST_MAIN(PcrViewTest)
#include "tst_pcrview.moc"
PCRVIEW_SOURCE_8

  cat > "$srcdir/PcrView/LICENSE" <<'PCRVIEW_SOURCE_9'
                    GNU GENERAL PUBLIC LICENSE
                       Version 3, 29 June 2007

 Copyright (C) 2007 Free Software Foundation, Inc. <https://fsf.org/>
 Everyone is permitted to copy and distribute verbatim copies
 of this license document, but changing it is not allowed.

                            Preamble

  The GNU General Public License is a free, copyleft license for
software and other kinds of works.

  The licenses for most software and other practical works are designed
to take away your freedom to share and change the works.  By contrast,
the GNU General Public License is intended to guarantee your freedom to
share and change all versions of a program--to make sure it remains free
software for all its users.  We, the Free Software Foundation, use the
GNU General Public License for most of our software; it applies also to
any other work released this way by its authors.  You can apply it to
your programs, too.

  When we speak of free software, we are referring to freedom, not
price.  Our General Public Licenses are designed to make sure that you
have the freedom to distribute copies of free software (and charge for
them if you wish), that you receive source code or can get it if you
want it, that you can change the software or use pieces of it in new
free programs, and that you know you can do these things.

  To protect your rights, we need to prevent others from denying you
these rights or asking you to surrender the rights.  Therefore, you have
certain responsibilities if you distribute copies of the software, or if
you modify it: responsibilities to respect the freedom of others.

  For example, if you distribute copies of such a program, whether
gratis or for a fee, you must pass on to the recipients the same
freedoms that you received.  You must make sure that they, too, receive
or can get the source code.  And you must show them these terms so they
know their rights.

  Developers that use the GNU GPL protect your rights with two steps:
(1) assert copyright on the software, and (2) offer you this License
giving you legal permission to copy, distribute and/or modify it.

  For the developers' and authors' protection, the GPL clearly explains
that there is no warranty for this free software.  For both users' and
authors' sake, the GPL requires that modified versions be marked as
changed, so that their problems will not be attributed erroneously to
authors of previous versions.

  Some devices are designed to deny users access to install or run
modified versions of the software inside them, although the manufacturer
can do so.  This is fundamentally incompatible with the aim of
protecting users' freedom to change the software.  The systematic
pattern of such abuse occurs in the area of products for individuals to
use, which is precisely where it is most unacceptable.  Therefore, we
have designed this version of the GPL to prohibit the practice for those
products.  If such problems arise substantially in other domains, we
stand ready to extend this provision to those domains in future versions
of the GPL, as needed to protect the freedom of users.

  Finally, every program is threatened constantly by software patents.
States should not allow patents to restrict development and use of
software on general-purpose computers, but in those that do, we wish to
avoid the special danger that patents applied to a free program could
make it effectively proprietary.  To prevent this, the GPL assures that
patents cannot be used to render the program non-free.

  The precise terms and conditions for copying, distribution and
modification follow.

                       TERMS AND CONDITIONS

  0. Definitions.

  "This License" refers to version 3 of the GNU General Public License.

  "Copyright" also means copyright-like laws that apply to other kinds of
works, such as semiconductor masks.

  "The Program" refers to any copyrightable work licensed under this
License.  Each licensee is addressed as "you".  "Licensees" and
"recipients" may be individuals or organizations.

  To "modify" a work means to copy from or adapt all or part of the work
in a fashion requiring copyright permission, other than the making of an
exact copy.  The resulting work is called a "modified version" of the
earlier work or a work "based on" the earlier work.

  A "covered work" means either the unmodified Program or a work based
on the Program.

  To "propagate" a work means to do anything with it that, without
permission, would make you directly or secondarily liable for
infringement under applicable copyright law, except executing it on a
computer or modifying a private copy.  Propagation includes copying,
distribution (with or without modification), making available to the
public, and in some countries other activities as well.

  To "convey" a work means any kind of propagation that enables other
parties to make or receive copies.  Mere interaction with a user through
a computer network, with no transfer of a copy, is not conveying.

  An interactive user interface displays "Appropriate Legal Notices"
to the extent that it includes a convenient and prominently visible
feature that (1) displays an appropriate copyright notice, and (2)
tells the user that there is no warranty for the work (except to the
extent that warranties are provided), that licensees may convey the
work under this License, and how to view a copy of this License.  If
the interface presents a list of user commands or options, such as a
menu, a prominent item in the list meets this criterion.

  1. Source Code.

  The "source code" for a work means the preferred form of the work
for making modifications to it.  "Object code" means any non-source
form of a work.

  A "Standard Interface" means an interface that either is an official
standard defined by a recognized standards body, or, in the case of
interfaces specified for a particular programming language, one that
is widely used among developers working in that language.

  The "System Libraries" of an executable work include anything, other
than the work as a whole, that (a) is included in the normal form of
packaging a Major Component, but which is not part of that Major
Component, and (b) serves only to enable use of the work with that
Major Component, or to implement a Standard Interface for which an
implementation is available to the public in source code form.  A
"Major Component", in this context, means a major essential component
(kernel, window system, and so on) of the specific operating system
(if any) on which the executable work runs, or a compiler used to
produce the work, or an object code interpreter used to run it.

  The "Corresponding Source" for a work in object code form means all
the source code needed to generate, install, and (for an executable
work) run the object code and to modify the work, including scripts to
control those activities.  However, it does not include the work's
System Libraries, or general-purpose tools or generally available free
programs which are used unmodified in performing those activities but
which are not part of the work.  For example, Corresponding Source
includes interface definition files associated with source files for
the work, and the source code for shared libraries and dynamically
linked subprograms that the work is specifically designed to require,
such as by intimate data communication or control flow between those
subprograms and other parts of the work.

  The Corresponding Source need not include anything that users
can regenerate automatically from other parts of the Corresponding
Source.

  The Corresponding Source for a work in source code form is that
same work.

  2. Basic Permissions.

  All rights granted under this License are granted for the term of
copyright on the Program, and are irrevocable provided the stated
conditions are met.  This License explicitly affirms your unlimited
permission to run the unmodified Program.  The output from running a
covered work is covered by this License only if the output, given its
content, constitutes a covered work.  This License acknowledges your
rights of fair use or other equivalent, as provided by copyright law.

  You may make, run and propagate covered works that you do not
convey, without conditions so long as your license otherwise remains
in force.  You may convey covered works to others for the sole purpose
of having them make modifications exclusively for you, or provide you
with facilities for running those works, provided that you comply with
the terms of this License in conveying all material for which you do
not control copyright.  Those thus making or running the covered works
for you must do so exclusively on your behalf, under your direction
and control, on terms that prohibit them from making any copies of
your copyrighted material outside their relationship with you.

  Conveying under any other circumstances is permitted solely under
the conditions stated below.  Sublicensing is not allowed; section 10
makes it unnecessary.

  3. Protecting Users' Legal Rights From Anti-Circumvention Law.

  No covered work shall be deemed part of an effective technological
measure under any applicable law fulfilling obligations under article
11 of the WIPO copyright treaty adopted on 20 December 1996, or
similar laws prohibiting or restricting circumvention of such
measures.

  When you convey a covered work, you waive any legal power to forbid
circumvention of technological measures to the extent such circumvention
is effected by exercising rights under this License with respect to
the covered work, and you disclaim any intention to limit operation or
modification of the work as a means of enforcing, against the work's
users, your or third parties' legal rights to forbid circumvention of
technological measures.

  4. Conveying Verbatim Copies.

  You may convey verbatim copies of the Program's source code as you
receive it, in any medium, provided that you conspicuously and
appropriately publish on each copy an appropriate copyright notice;
keep intact all notices stating that this License and any
non-permissive terms added in accord with section 7 apply to the code;
keep intact all notices of the absence of any warranty; and give all
recipients a copy of this License along with the Program.

  You may charge any price or no price for each copy that you convey,
and you may offer support or warranty protection for a fee.

  5. Conveying Modified Source Versions.

  You may convey a work based on the Program, or the modifications to
produce it from the Program, in the form of source code under the
terms of section 4, provided that you also meet all of these conditions:

    a) The work must carry prominent notices stating that you modified
    it, and giving a relevant date.

    b) The work must carry prominent notices stating that it is
    released under this License and any conditions added under section
    7.  This requirement modifies the requirement in section 4 to
    "keep intact all notices".

    c) You must license the entire work, as a whole, under this
    License to anyone who comes into possession of a copy.  This
    License will therefore apply, along with any applicable section 7
    additional terms, to the whole of the work, and all its parts,
    regardless of how they are packaged.  This License gives no
    permission to license the work in any other way, but it does not
    invalidate such permission if you have separately received it.

    d) If the work has interactive user interfaces, each must display
    Appropriate Legal Notices; however, if the Program has interactive
    interfaces that do not display Appropriate Legal Notices, your
    work need not make them do so.

  A compilation of a covered work with other separate and independent
works, which are not by their nature extensions of the covered work,
and which are not combined with it such as to form a larger program,
in or on a volume of a storage or distribution medium, is called an
"aggregate" if the compilation and its resulting copyright are not
used to limit the access or legal rights of the compilation's users
beyond what the individual works permit.  Inclusion of a covered work
in an aggregate does not cause this License to apply to the other
parts of the aggregate.

  6. Conveying Non-Source Forms.

  You may convey a covered work in object code form under the terms
of sections 4 and 5, provided that you also convey the
machine-readable Corresponding Source under the terms of this License,
in one of these ways:

    a) Convey the object code in, or embodied in, a physical product
    (including a physical distribution medium), accompanied by the
    Corresponding Source fixed on a durable physical medium
    customarily used for software interchange.

    b) Convey the object code in, or embodied in, a physical product
    (including a physical distribution medium), accompanied by a
    written offer, valid for at least three years and valid for as
    long as you offer spare parts or customer support for that product
    model, to give anyone who possesses the object code either (1) a
    copy of the Corresponding Source for all the software in the
    product that is covered by this License, on a durable physical
    medium customarily used for software interchange, for a price no
    more than your reasonable cost of physically performing this
    conveying of source, or (2) access to copy the
    Corresponding Source from a network server at no charge.

    c) Convey individual copies of the object code with a copy of the
    written offer to provide the Corresponding Source.  This
    alternative is allowed only occasionally and noncommercially, and
    only if you received the object code with such an offer, in accord
    with subsection 6b.

    d) Convey the object code by offering access from a designated
    place (gratis or for a charge), and offer equivalent access to the
    Corresponding Source in the same way through the same place at no
    further charge.  You need not require recipients to copy the
    Corresponding Source along with the object code.  If the place to
    copy the object code is a network server, the Corresponding Source
    may be on a different server (operated by you or a third party)
    that supports equivalent copying facilities, provided you maintain
    clear directions next to the object code saying where to find the
    Corresponding Source.  Regardless of what server hosts the
    Corresponding Source, you remain obligated to ensure that it is
    available for as long as needed to satisfy these requirements.

    e) Convey the object code using peer-to-peer transmission, provided
    you inform other peers where the object code and Corresponding
    Source of the work are being offered to the general public at no
    charge under subsection 6d.

  A separable portion of the object code, whose source code is excluded
from the Corresponding Source as a System Library, need not be
included in conveying the object code work.

  A "User Product" is either (1) a "consumer product", which means any
tangible personal property which is normally used for personal, family,
or household purposes, or (2) anything designed or sold for incorporation
into a dwelling.  In determining whether a product is a consumer product,
doubtful cases shall be resolved in favor of coverage.  For a particular
product received by a particular user, "normally used" refers to a
typical or common use of that class of product, regardless of the status
of the particular user or of the way in which the particular user
actually uses, or expects or is expected to use, the product.  A product
is a consumer product regardless of whether the product has substantial
commercial, industrial or non-consumer uses, unless such uses represent
the only significant mode of use of the product.

  "Installation Information" for a User Product means any methods,
procedures, authorization keys, or other information required to install
and execute modified versions of a covered work in that User Product from
a modified version of its Corresponding Source.  The information must
suffice to ensure that the continued functioning of the modified object
code is in no case prevented or interfered with solely because
modification has been made.

  If you convey an object code work under this section in, or with, or
specifically for use in, a User Product, and the conveying occurs as
part of a transaction in which the right of possession and use of the
User Product is transferred to the recipient in perpetuity or for a
fixed term (regardless of how the transaction is characterized), the
Corresponding Source conveyed under this section must be accompanied
by the Installation Information.  But this requirement does not apply
if neither you nor any third party retains the ability to install
modified object code on the User Product (for example, the work has
been installed in ROM).

  The requirement to provide Installation Information does not include a
requirement to continue to provide support service, warranty, or updates
for a work that has been modified or installed by the recipient, or for
the User Product in which it has been modified or installed.  Access to a
network may be denied when the modification itself materially and
adversely affects the operation of the network or violates the rules and
protocols for communication across the network.

  Corresponding Source conveyed, and Installation Information provided,
in accord with this section must be in a format that is publicly
documented (and with an implementation available to the public in
source code form), and must require no special password or key for
unpacking, reading or copying.

  7. Additional Terms.

  "Additional permissions" are terms that supplement the terms of this
License by making exceptions from one or more of its conditions.
Additional permissions that are applicable to the entire Program shall
be treated as though they were included in this License, to the extent
that they are valid under applicable law.  If additional permissions
apply only to part of the Program, that part may be used separately
under those permissions, but the entire Program remains governed by
this License without regard to the additional permissions.

  When you convey a copy of a covered work, you may at your option
remove any additional permissions from that copy, or from any part of
it.  (Additional permissions may be written to require their own
removal in certain cases when you modify the work.)  You may place
additional permissions on material, added by you to a covered work,
for which you have or can give appropriate copyright permission.

  Notwithstanding any other provision of this License, for material you
add to a covered work, you may (if authorized by the copyright holders of
that material) supplement the terms of this License with terms:

    a) Disclaiming warranty or limiting liability differently from the
    terms of sections 15 and 16 of this License; or

    b) Requiring preservation of specified reasonable legal notices or
    author attributions in that material or in the Appropriate Legal
    Notices displayed by works containing it; or

    c) Prohibiting misrepresentation of the origin of that material, or
    requiring that modified versions of such material be marked in
    reasonable ways as different from the original version; or

    d) Limiting the use for publicity purposes of names of licensors or
    authors of the material; or

    e) Declining to grant rights under trademark law for use of some
    trade names, trademarks, or service marks; or

    f) Requiring indemnification of licensors and authors of that
    material by anyone who conveys the material (or modified versions of
    it) with contractual assumptions of liability to the recipient, for
    any liability that these contractual assumptions directly impose on
    those licensors and authors.

  All other non-permissive additional terms are considered "further
restrictions" within the meaning of section 10.  If the Program as you
received it, or any part of it, contains a notice stating that it is
governed by this License along with a term that is a further
restriction, you may remove that term.  If a license document contains
a further restriction but permits relicensing or conveying under this
License, you may add to a covered work material governed by the terms
of that license document, provided that the further restriction does
not survive such relicensing or conveying.

  If you add terms to a covered work in accord with this section, you
must place, in the relevant source files, a statement of the
additional terms that apply to those files, or a notice indicating
where to find the applicable terms.

  Additional terms, permissive or non-permissive, may be stated in the
form of a separately written license, or stated as exceptions;
the above requirements apply either way.

  8. Termination.

  You may not propagate or modify a covered work except as expressly
provided under this License.  Any attempt otherwise to propagate or
modify it is void, and will automatically terminate your rights under
this License (including any patent licenses granted under the third
paragraph of section 11).

  However, if you cease all violation of this License, then your
license from a particular copyright holder is reinstated (a)
provisionally, unless and until the copyright holder explicitly and
finally terminates your license, and (b) permanently, if the copyright
holder fails to notify you of the violation by some reasonable means
prior to 60 days after the cessation.

  Moreover, your license from a particular copyright holder is
reinstated permanently if the copyright holder notifies you of the
violation by some reasonable means, this is the first time you have
received notice of violation of this License (for any work) from that
copyright holder, and you cure the violation prior to 30 days after
your receipt of the notice.

  Termination of your rights under this section does not terminate the
licenses of parties who have received copies or rights from you under
this License.  If your rights have been terminated and not permanently
reinstated, you do not qualify to receive new licenses for the same
material under section 10.

  9. Acceptance Not Required for Having Copies.

  You are not required to accept this License in order to receive or
run a copy of the Program.  Ancillary propagation of a covered work
occurring solely as a consequence of using peer-to-peer transmission
to receive a copy likewise does not require acceptance.  However,
nothing other than this License grants you permission to propagate or
modify any covered work.  These actions infringe copyright if you do
not accept this License.  Therefore, by modifying or propagating a
covered work, you indicate your acceptance of this License to do so.

  10. Automatic Licensing of Downstream Recipients.

  Each time you convey a covered work, the recipient automatically
receives a license from the original licensors, to run, modify and
propagate that work, subject to this License.  You are not responsible
for enforcing compliance by third parties with this License.

  An "entity transaction" is a transaction transferring control of an
organization, or substantially all assets of one, or subdividing an
organization, or merging organizations.  If propagation of a covered
work results from an entity transaction, each party to that
transaction who receives a copy of the work also receives whatever
licenses to the work the party's predecessor in interest had or could
give under the previous paragraph, plus a right to possession of the
Corresponding Source of the work from the predecessor in interest, if
the predecessor has it or can get it with reasonable efforts.

  You may not impose any further restrictions on the exercise of the
rights granted or affirmed under this License.  For example, you may
not impose a license fee, royalty, or other charge for exercise of
rights granted under this License, and you may not initiate litigation
(including a cross-claim or counterclaim in a lawsuit) alleging that
any patent claim is infringed by making, using, selling, offering for
sale, or importing the Program or any portion of it.

  11. Patents.

  A "contributor" is a copyright holder who authorizes use under this
License of the Program or a work on which the Program is based.  The
work thus licensed is called the contributor's "contributor version".

  A contributor's "essential patent claims" are all patent claims
owned or controlled by the contributor, whether already acquired or
hereafter acquired, that would be infringed by some manner, permitted
by this License, of making, using, or selling its contributor version,
but do not include claims that would be infringed only as a
consequence of further modification of the contributor version.  For
purposes of this definition, "control" includes the right to grant
patent sublicenses in a manner consistent with the requirements of
this License.

  Each contributor grants you a non-exclusive, worldwide, royalty-free
patent license under the contributor's essential patent claims, to
make, use, sell, offer for sale, import and otherwise run, modify and
propagate the contents of its contributor version.

  In the following three paragraphs, a "patent license" is any express
agreement or commitment, however denominated, not to enforce a patent
(such as an express permission to practice a patent or covenant not to
sue for patent infringement).  To "grant" such a patent license to a
party means to make such an agreement or commitment not to enforce a
patent against the party.

  If you convey a covered work, knowingly relying on a patent license,
and the Corresponding Source of the work is not available for anyone
to copy, free of charge and under the terms of this License, through a
publicly available network server or other readily accessible means,
then you must either (1) cause the Corresponding Source to be so
available, or (2) arrange to deprive yourself of the benefit of the
patent license for this particular work, or (3) arrange, in a manner
consistent with the requirements of this License, to extend the patent
license to downstream recipients.  "Knowingly relying" means you have
actual knowledge that, but for the patent license, your conveying the
covered work in a country, or your recipient's use of the covered work
in a country, would infringe one or more identifiable patents in that
country that you have reason to believe are valid.

  If, pursuant to or in connection with a single transaction or
arrangement, you convey, or propagate by procuring conveyance of, a
covered work, and grant a patent license to some of the parties
receiving the covered work authorizing them to use, propagate, modify
or convey a specific copy of the covered work, then the patent license
you grant is automatically extended to all recipients of the covered
work and works based on it.

  A patent license is "discriminatory" if it does not include within
the scope of its coverage, prohibits the exercise of, or is
conditioned on the non-exercise of one or more of the rights that are
specifically granted under this License.  You may not convey a covered
work if you are a party to an arrangement with a third party that is
in the business of distributing software, under which you make payment
to the third party based on the extent of your activity of conveying
the work, and under which the third party grants, to any of the
parties who would receive the covered work from you, a discriminatory
patent license (a) in connection with copies of the covered work
conveyed by you (or copies made from those copies), or (b) primarily
for and in connection with specific products or compilations that
contain the covered work, unless you entered into that arrangement,
or that patent license was granted, prior to 28 March 2007.

  Nothing in this License shall be construed as excluding or limiting
any implied license or other defenses to infringement that may
otherwise be available to you under applicable patent law.

  12. No Surrender of Others' Freedom.

  If conditions are imposed on you (whether by court order, agreement or
otherwise) that contradict the conditions of this License, they do not
excuse you from the conditions of this License.  If you cannot convey a
covered work so as to satisfy simultaneously your obligations under this
License and any other pertinent obligations, then as a consequence you may
not convey it at all.  For example, if you agree to terms that obligate you
to collect a royalty for further conveying from those to whom you convey
the Program, the only way you could satisfy both those terms and this
License would be to refrain entirely from conveying the Program.

  13. Use with the GNU Affero General Public License.

  Notwithstanding any other provision of this License, you have
permission to link or combine any covered work with a work licensed
under version 3 of the GNU Affero General Public License into a single
combined work, and to convey the resulting work.  The terms of this
License will continue to apply to the part which is the covered work,
but the special requirements of the GNU Affero General Public License,
section 13, concerning interaction through a network will apply to the
combination as such.

  14. Revised Versions of this License.

  The Free Software Foundation may publish revised and/or new versions of
the GNU General Public License from time to time.  Such new versions will
be similar in spirit to the present version, but may differ in detail to
address new problems or concerns.

  Each version is given a distinguishing version number.  If the
Program specifies that a certain numbered version of the GNU General
Public License "or any later version" applies to it, you have the
option of following the terms and conditions either of that numbered
version or of any later version published by the Free Software
Foundation.  If the Program does not specify a version number of the
GNU General Public License, you may choose any version ever published
by the Free Software Foundation.

  If the Program specifies that a proxy can decide which future
versions of the GNU General Public License can be used, that proxy's
public statement of acceptance of a version permanently authorizes you
to choose that version for the Program.

  Later license versions may give you additional or different
permissions.  However, no additional obligations are imposed on any
author or copyright holder as a result of your choosing to follow a
later version.

  15. Disclaimer of Warranty.

  THERE IS NO WARRANTY FOR THE PROGRAM, TO THE EXTENT PERMITTED BY
APPLICABLE LAW.  EXCEPT WHEN OTHERWISE STATED IN WRITING THE COPYRIGHT
HOLDERS AND/OR OTHER PARTIES PROVIDE THE PROGRAM "AS IS" WITHOUT WARRANTY
OF ANY KIND, EITHER EXPRESSED OR IMPLIED, INCLUDING, BUT NOT LIMITED TO,
THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
PURPOSE.  THE ENTIRE RISK AS TO THE QUALITY AND PERFORMANCE OF THE PROGRAM
IS WITH YOU.  SHOULD THE PROGRAM PROVE DEFECTIVE, YOU ASSUME THE COST OF
ALL NECESSARY SERVICING, REPAIR OR CORRECTION.

  16. Limitation of Liability.

  IN NO EVENT UNLESS REQUIRED BY APPLICABLE LAW OR AGREED TO IN WRITING
WILL ANY COPYRIGHT HOLDER, OR ANY OTHER PARTY WHO MODIFIES AND/OR CONVEYS
THE PROGRAM AS PERMITTED ABOVE, BE LIABLE TO YOU FOR DAMAGES, INCLUDING ANY
GENERAL, SPECIAL, INCIDENTAL OR CONSEQUENTIAL DAMAGES ARISING OUT OF THE
USE OR INABILITY TO USE THE PROGRAM (INCLUDING BUT NOT LIMITED TO LOSS OF
DATA OR DATA BEING RENDERED INACCURATE OR LOSSES SUSTAINED BY YOU OR THIRD
PARTIES OR A FAILURE OF THE PROGRAM TO OPERATE WITH ANY OTHER PROGRAMS),
EVEN IF SUCH HOLDER OR OTHER PARTY HAS BEEN ADVISED OF THE POSSIBILITY OF
SUCH DAMAGES.

  17. Interpretation of Sections 15 and 16.

  If the disclaimer of warranty and limitation of liability provided
above cannot be given local legal effect according to their terms,
reviewing courts shall apply local law that most closely approximates
an absolute waiver of all civil liability in connection with the
Program, unless a warranty or assumption of liability accompanies a
copy of the Program in return for a fee.

                     END OF TERMS AND CONDITIONS

            How to Apply These Terms to Your New Programs

  If you develop a new program, and you want it to be of the greatest
possible use to the public, the best way to achieve this is to make it
free software which everyone can redistribute and change under these terms.

  To do so, attach the following notices to the program.  It is safest
to attach them to the start of each source file to most effectively
state the exclusion of warranty; and each file should have at least
the "copyright" line and a pointer to where the full notice is found.

    <one line to give the program's name and a brief idea of what it does.>
    Copyright (C) <year>  <name of author>

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <https://www.gnu.org/licenses/>.

Also add information on how to contact you by electronic and paper mail.

  If the program does terminal interaction, make it output a short
notice like this when it starts in an interactive mode:

    <program>  Copyright (C) <year>  <name of author>
    This program comes with ABSOLUTELY NO WARRANTY; for details type `show w'.
    This is free software, and you are welcome to redistribute it
    under certain conditions; type `show c' for details.

The hypothetical commands `show w' and `show c' should show the appropriate
parts of the General Public License.  Of course, your program's commands
might be different; for a GUI interface, you would use an "about box".

  You should also get your employer (if you work as a programmer) or school,
if any, to sign a "copyright disclaimer" for the program, if necessary.
For more information on this, and how to apply and follow the GNU GPL, see
<https://www.gnu.org/licenses/>.

  The GNU General Public License does not permit incorporating your program
into proprietary programs.  If your program is a subroutine library, you
may consider it more useful to permit linking proprietary applications with
the library.  If this is what you want to do, use the GNU Lesser General
Public License instead of this License.  But first, please read
<https://www.gnu.org/licenses/why-not-lgpl.html>.
PCRVIEW_SOURCE_9

  cat > "$srcdir/PcrView/README.md" <<'PCRVIEW_SOURCE_10'
![PcrView — TPM PCR monitor for KDE Plasma](assets/pcrview-banner.svg)

See your TPM measurements at a glance on the KDE Plasma 6 desktop.

## Get started

1. Download the package for your system from [GitHub Releases](https://github.com/sisit135/PcrView/releases).
2. Open a terminal in the download folder and install it.
   - Arch Linux x86_64: `sudo pacman -U ./pcrview-*.pkg.tar.zst`
   - Debian 13 amd64: `sudo apt install ./pcrview_*.deb`
3. Open Plasma’s **Add Widgets** menu and add **PcrView** to your desktop.
4. Right-click the widget to choose which PCRs to show or select **Refresh**. Hover over it to see the full digests.

[Documentation](docs/README.md) · [GPLv3 license](LICENSE)
PCRVIEW_SOURCE_10

  cat > "$srcdir/PcrView/assets/pcrview-banner.svg" <<'PCRVIEW_SOURCE_11'
<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg"
     xmlns:inkscape="http://www.inkscape.org/namespaces/inkscape"
     width="1200" height="360" viewBox="0 0 1200 360"
     role="img" aria-labelledby="banner-title banner-description">
  <title id="banner-title">PcrView</title>
  <desc id="banner-description">TPM PCR monitor for KDE Plasma. A shield on a chip, surrounded by lock, key, and fingerprint icons on a navy to teal gradient.</desc>

  <defs>
    <linearGradient id="background-gradient" x1="0" y1="0" x2="1200" y2="360"
                    gradientUnits="userSpaceOnUse">
      <stop offset="0" stop-color="#101b34"/>
      <stop offset="1" stop-color="#124b4e"/>
    </linearGradient>
  </defs>

  <g id="background" inkscape:groupmode="layer" inkscape:label="Background">
    <rect width="1200" height="360" fill="url(#background-gradient)"/>
  </g>

  <g id="scattered-icons" inkscape:groupmode="layer" inkscape:label="Scattered security icons"
     fill="none" stroke="#8de2da" stroke-width="2.5" stroke-linecap="round" stroke-linejoin="round">
    <g id="padlock" inkscape:label="Padlock" transform="translate(756 88) rotate(-13)" opacity="0.62">
      <rect x="-17" y="-4" width="34" height="25" rx="4"/>
      <path d="M-10-4v-8a10 10 0 0 1 20 0v8 M0 5v7"/>
    </g>
    <g id="key" inkscape:label="Key" transform="translate(1085 87) rotate(-24)" opacity="0.66">
      <circle cx="-11" cy="0" r="10"/>
      <path d="M-1 0h31 M18 0v7 M26 0v5"/>
    </g>
    <g id="fingerprint" inkscape:label="Fingerprint" transform="translate(783 269) rotate(13)" opacity="0.59">
      <path d="M-17 0a17 17 0 0 1 34 0c0 9-1 13-3 19
               M-11 5V0a11 11 0 0 1 22 0c0 8-1 14-4 20
               M-6 17c1-4 1-8 1-13V0a5 5 0 0 1 10 0c0 7-1 14-4 20
               M0 0c0 8-1 14-3 19 M-12 15l1-4"/>
    </g>
    <g id="small-shield" inkscape:label="Small shield" transform="translate(1109 251) rotate(12)" opacity="0.57">
      <path d="M0-20c6 5 12 6 18 7v11c0 11-8 18-18 23C-10 16-18 9-18-2v-11c6-1 12-2 18-7z
               M-7 0l5 5 9-10"/>
    </g>
    <g id="accent-dots" inkscape:label="Accent dots" fill="#9beee3" stroke="none" opacity="0.48">
      <circle cx="714" cy="191" r="3"/>
      <circle cx="844" cy="61" r="2.5"/>
      <circle cx="1038" cy="289" r="3"/>
      <circle cx="1141" cy="150" r="2.5"/>
    </g>
  </g>

  <g id="chip-illustration" inkscape:groupmode="layer" inkscape:label="TPM chip and shield"
     transform="translate(935 180)">
    <rect x="-73" y="-73" width="146" height="146" rx="23" fill="#123745"
          stroke="#8ee9dd" stroke-width="3"/>
    <rect x="-59" y="-59" width="118" height="118" rx="15" fill="none"
          stroke="#7ed2c9" stroke-opacity="0.34" stroke-width="1.5"/>
    <path id="chip-pins" d="M-40-73v-16 M0-73v-16 M40-73v-16
                           M-40 73v16 M0 73v16 M40 73v16
                           M-73-40h-16 M-73 0h-16 M-73 40h-16
                           M73-40h16 M73 0h16 M73 40h16"
          fill="none" stroke="#81d7ce" stroke-width="3" stroke-linecap="round"/>
    <path id="main-shield" d="M0-40c11 8 24 12 37 14v21c0 20-14 35-37 47C-23 30-37 15-37-5v-21c13-2 26-6 37-14z"
          fill="#1b5158" stroke="#a1f3e5" stroke-width="3" stroke-linejoin="round"/>
    <path id="checkmark" d="m-14 0 10 10L17-11" fill="none" stroke="#c7fff0"
          stroke-width="4" stroke-linecap="round" stroke-linejoin="round"/>
  </g>

  <g id="typography" inkscape:groupmode="layer" inkscape:label="Editable heading and subtitle"
     font-family="-apple-system-body, ui-sans-serif, -apple-system, system-ui, Segoe UI, Helvetica, Apple Color Emoji, Arial, sans-serif, Segoe UI Emoji, Segoe UI Symbol">
    <text id="product-name" x="76" y="169" font-size="90" font-weight="700"
          letter-spacing="-3" fill="#f2fcff">PcrView</text>
    <text id="product-description" x="82" y="228" font-size="34"
          fill="#bce3e7">TPM PCR monitor for KDE Plasma</text>
  </g>
</svg>
PCRVIEW_SOURCE_11

  cat > "$srcdir/PcrView/docs/README.md" <<'PCRVIEW_SOURCE_12'
# PcrView documentation

## Configure the widget

Right-click PcrView and open its settings. Choose the PCRs and hash bank, then
adjust the icon, label, digest length, and refresh interval. Enter PCR indices
from 0 to 23 as a comma- or space-separated list. Set the refresh interval to
`0` to refresh manually from the right-click menu. Hover over the widget to see
the full digests.

### PCR backends

| Backend | When to use it |
| --- | --- |
| Automatic | Start here. PcrView reads Linux TPM sysfs first, then falls back to TPM2-TSS. |
| Linux TPM sysfs | Read PCR measurements exposed by the kernel. The default TPM directory is `/sys/class/tpm/tpm0`. |
| TPM2-TSS | Read directly through the TPM2-TSS API. Give your session access to the configured TPM device, which defaults to `/dev/tpmrm0`. |
| systemd-analyze JSON | Use the JSON output of `systemd-analyze pcrs`. systemd chooses its own hash bank. Use sysfs or TPM2-TSS to select a bank explicitly. |

If PcrView displays **TPM not found**, check that a TPM is available and enabled
in the machine’s firmware. PcrView highlights all-zero digests and links to
[fwupd’s guidance on empty PCRs](https://fwupd.github.io/libfwupdplugin/hsi.html#empty-pcr-in-tpm).

## Get development builds

Download packages from a successful **Build packages** run in
[GitHub Actions](https://github.com/sisit135/PcrView/actions/workflows/packages.yml).
On Arch, you can also build from the included `PKGBUILD` with `makepkg -si`.

## Verify release provenance

Pushing the `v1.0` tag builds version `1.0.0` and publishes the release after
GitHub attests the binary packages, Arch source archive, and `PKGBUILD`.
Verify a downloaded file with the GitHub CLI. Substitute the filename to check
another release asset.

```sh
gh attestation verify ./pcrview_1.0.0-1_amd64.deb \
  --repo sisit135/PcrView \
  --signer-workflow sisit135/PcrView/.github/workflows/packages.yml \
  --source-ref refs/tags/v1.0
```

## Build from source

Install CMake, Ninja, ECM, pkg-config, and the development libraries for Qt 6,
KDE Frameworks 6, libplasma, and TPM2-TSS. From the project directory, run:

```sh
cmake -S . -B build -G Ninja -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_TESTING=OFF
cmake --build build
```

To run the integration tests, configure with `-DBUILD_TESTING=ON`, build, and
run `ctest --test-dir build --output-on-failure`.

Regenerate the standalone Arch recipe after changing its embedded files:

```sh
python3 packaging/make-pkgbuild.py
```
PCRVIEW_SOURCE_12
}

build() {
  cmake -S "$srcdir/PcrView" -B "$srcdir/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=None -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_TESTING=OFF
  cmake --build "$srcdir/build"
}

package() {
  DESTDIR="$pkgdir" cmake --install "$srcdir/build"
  install -Dm644 "$srcdir/PcrView/LICENSE" \
    "$pkgdir/usr/share/licenses/$pkgname/LICENSE"
  install -Dm644 "$srcdir/PcrView/README.md" \
    "$pkgdir/usr/share/doc/$pkgname/README.md"
  install -Dm644 "$srcdir/PcrView/assets/pcrview-banner.svg" \
    "$pkgdir/usr/share/doc/$pkgname/assets/pcrview-banner.svg"
  install -Dm644 "$srcdir/PcrView/docs/README.md" \
    "$pkgdir/usr/share/doc/$pkgname/docs/README.md"
}
