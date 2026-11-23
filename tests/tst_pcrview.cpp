#include <QAction>
#include <QDir>
#include <QFile>
#include <QPointer>
#include <QQuickItem>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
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

private Q_SLOTS:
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
        QVERIFY(!m_applet->property("pcrError").toString().isEmpty());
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
};

QTEST_MAIN(PcrViewTest)
#include "tst_pcrview.moc"
