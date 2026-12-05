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
