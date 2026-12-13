// sheaf — merge, reorder, rotate, split, and compress PDFs locally.

#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>

#include <cstdio>

#include "backend.h"
#include "cli.h"
#include "pageprovider.h"
#include "portalfilepicker.h"
#include "signatures.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    const QByteArray first = argc > 1 ? QByteArray(argv[1]) : QByteArray();
    const bool versionFlag = (first == "--version" || first == "-v");
    const bool helpFlag = (first == "--help" || first == "-h");
    const bool cliMode = versionFlag || helpFlag || (!first.isEmpty() && isCliCommand(QString::fromUtf8(first)));

    if (cliMode) {
        // Commands and help draw no window, so they must work without a display
        // even when QT_QPA_PLATFORM=wayland is set in the environment.
        qputenv("QT_QPA_PLATFORM", "offscreen");
        qputenv("QT_QPA_PLATFORMTHEME", "generic");
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("sheaf"));
    app.setApplicationVersion(QStringLiteral("0.2.2"));

    // Matches the window to sheaf.desktop so the compositor (Wayland app_id)
    // and launcher pick up the installed icon.
    app.setDesktopFileName(QStringLiteral("sheaf"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("sheaf"), QIcon(QStringLiteral(":/sheaf.svg"))));

    QStringList args = app.arguments();
    if (versionFlag) {
        printf("sheaf %s\n", qPrintable(app.applicationVersion()));
        return 0;
    }
    if (cliMode) {
        const QStringList cliArgs = QStringList{QStringLiteral("sheaf")}
                                    + (helpFlag ? QStringList{QStringLiteral("help")} : args.mid(1));
        return runCli(cliArgs);
    }
    if (first == "open")
        args.removeAt(1);

    QQuickStyle::setStyle(QStringLiteral("Material"));
    qmlRegisterType<SignaturePad>("Sheaf", 1, 0, "SignaturePad");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    PortalFilePicker picker;
    SignatureLibrary signatures;
    auto *provider = new PageProvider();
    Backend backend(&picker, provider, &signatures);
    QObject::connect(&translator, &Translator::changed, &backend, &Backend::retranslate);
    QObject::connect(&backend, &Backend::readyToQuit, &app, &QCoreApplication::quit);

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    // Engine takes ownership of the image providers.
    engine.addImageProvider(QStringLiteral("pages"), provider);
    engine.addImageProvider(QStringLiteral("signatures"), new SignatureImageProvider(&signatures));
    engine.rootContext()->setContextProperty(QStringLiteral("translator"), &translator);
    engine.rootContext()->setContextProperty(QStringLiteral("theme"), &theme);
    engine.rootContext()->setContextProperty(QStringLiteral("backend"), &backend);
    engine.load(QUrl(QStringLiteral("qrc:/Main.qml")));
    if (engine.rootObjects().isEmpty())
        return 1;

    if (args.size() > 1) {
        QStringList initialPaths;
        for (int i = 1; i < args.size(); ++i) {
            const QUrl url = QUrl::fromUserInput(args.at(i), QDir::currentPath(), QUrl::AssumeLocalFile);
            initialPaths.append(url.isLocalFile() ? url.toLocalFile() : args.at(i));
        }
        backend.openPaths(initialPaths, false);
    }

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") != 0
                        || !shortcut->property("enabled").toBool()) {
                        continue;
                    }
                    bool matched = QKeySequence(shortcut->property("sequence").toString()) == key;
                    if (!matched) {
                        const QVariantList seqs = shortcut->property("sequences").toList();
                        for (const QVariant &v : seqs) {
                            if (QKeySequence(v.toString()) == key) {
                                matched = true;
                                break;
                            }
                        }
                    }
                    if (matched) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS")
                              ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS")
                              : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst())) {
                window->grabWindow().save(shot);
                window->setProperty("forceClosing", true);
            }
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
