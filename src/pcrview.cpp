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
