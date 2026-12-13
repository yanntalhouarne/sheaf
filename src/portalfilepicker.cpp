// Adapted from Omacut's PortalFilePicker (https://github.com/omacom/omacut),
// Copyright (c) David Heinemeier Hansson, MIT License.

#include "portalfilepicker.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QStandardPaths>

namespace {

struct PortalFilterRule {
    uint type;
    QString pattern;
};

using PortalFilterRules = QList<PortalFilterRule>;

struct PortalFileFilter {
    QString name;
    PortalFilterRules rules;
};

using PortalFileFilters = QList<PortalFileFilter>;

QDBusArgument &operator<<(QDBusArgument &argument, const PortalFilterRule &rule) {
    argument.beginStructure();
    argument << rule.type << rule.pattern;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, PortalFilterRule &rule) {
    argument.beginStructure();
    argument >> rule.type >> rule.pattern;
    argument.endStructure();
    return argument;
}

QDBusArgument &operator<<(QDBusArgument &argument, const PortalFileFilter &filter) {
    argument.beginStructure();
    argument << filter.name << filter.rules;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, PortalFileFilter &filter) {
    argument.beginStructure();
    argument >> filter.name >> filter.rules;
    argument.endStructure();
    return argument;
}

void registerPortalFilterTypes() {
    static const bool registered = [] {
        qDBusRegisterMetaType<PortalFilterRule>();
        qDBusRegisterMetaType<PortalFilterRules>();
        qDBusRegisterMetaType<PortalFileFilter>();
        qDBusRegisterMetaType<PortalFileFilters>();
        return true;
    }();
    Q_UNUSED(registered);
}

QString portalToken() {
    return QStringLiteral("sheaf_%1").arg(QRandomGenerator::global()->generate());
}

QByteArray portalPathBytes(const QString &path) {
    QByteArray bytes = path.toUtf8();
    bytes.append('\0');
    return bytes;
}

QString defaultFolder(const QString &preferred) {
    if (!preferred.isEmpty() && QDir(preferred).exists())
        return preferred;
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QDir(docs).exists() ? docs : QDir::homePath();
}

} // namespace

PortalFilePicker::PortalFilePicker(QObject *parent) : FilePicker(parent) {
    registerPortalFilterTypes();
}

PortalFilePicker::~PortalFilePicker() {
    closePendingRequest();
}

void PortalFilePicker::openInputs(bool append, const QString &startFolder) {
    const PortalFileFilter supported{
        tr("PDF & Image files"),
        {
            {1, QStringLiteral("application/pdf")},
            {0, QStringLiteral("*.pdf")},
            {1, QStringLiteral("image/png")},
            {1, QStringLiteral("image/jpeg")},
            {1, QStringLiteral("image/webp")},
            {0, QStringLiteral("*.png")},
            {0, QStringLiteral("*.jpg")},
            {0, QStringLiteral("*.jpeg")},
            {0, QStringLiteral("*.webp")},
            {0, QStringLiteral("*.bmp")},
            {0, QStringLiteral("*.tif")},
            {0, QStringLiteral("*.tiff")},
        },
    };
    const PortalFileFilter pdfOnly{
        tr("PDF documents"),
        {
            {1, QStringLiteral("application/pdf")},
            {0, QStringLiteral("*.pdf")},
        },
    };
    const PortalFileFilter imagesOnly{
        tr("Images"),
        {
            {1, QStringLiteral("image/png")},
            {1, QStringLiteral("image/jpeg")},
            {1, QStringLiteral("image/webp")},
            {0, QStringLiteral("*.png")},
            {0, QStringLiteral("*.jpg")},
            {0, QStringLiteral("*.jpeg")},
            {0, QStringLiteral("*.webp")},
            {0, QStringLiteral("*.bmp")},
            {0, QStringLiteral("*.tif")},
            {0, QStringLiteral("*.tiff")},
        },
    };
    const PortalFileFilter allFiles{tr("All files"), {{0, QStringLiteral("*")}}};

    QVariantMap options;
    options.insert(QStringLiteral("accept_label"), append ? tr("Add") : tr("Open"));
    options.insert(QStringLiteral("modal"), true);
    options.insert(QStringLiteral("multiple"), true);
    options.insert(QStringLiteral("current_folder"), portalPathBytes(defaultFolder(startFolder)));
    options.insert(QStringLiteral("filters"),
                   QVariant::fromValue(PortalFileFilters{supported, pdfOnly, imagesOnly, allFiles}));
    options.insert(QStringLiteral("current_filter"), QVariant::fromValue(supported));

    requestFile(QStringLiteral("OpenFile"),
                append ? tr("Add PDFs or Images") : tr("Open PDFs or Images"),
                options,
                append ? Action::Append : Action::Open);
}

void PortalFilePicker::savePdf(const QUrl &suggestedUrl, const QString &title,
                               const QString &acceptLabel, const QString &tag) {
    const QFileInfo target(suggestedUrl.toLocalFile());
    const PortalFileFilter pdfFilter{tr("PDF document"), {{0, QStringLiteral("*.pdf")}}};

    QVariantMap options;
    options.insert(QStringLiteral("accept_label"), acceptLabel);
    options.insert(QStringLiteral("modal"), true);
    options.insert(QStringLiteral("current_folder"), portalPathBytes(defaultFolder(target.absolutePath())));
    options.insert(QStringLiteral("current_name"),
                   target.fileName().isEmpty() ? QStringLiteral("document.pdf") : target.fileName());
    options.insert(QStringLiteral("filters"), QVariant::fromValue(PortalFileFilters{pdfFilter}));
    options.insert(QStringLiteral("current_filter"), QVariant::fromValue(pdfFilter));

    requestFile(QStringLiteral("SaveFile"), title, options, Action::Save, tag);
}

void PortalFilePicker::chooseFolder(const QString &title, const QString &startFolder, const QString &tag) {
    QVariantMap options;
    options.insert(QStringLiteral("accept_label"), tr("Split here"));
    options.insert(QStringLiteral("modal"), true);
    options.insert(QStringLiteral("directory"), true);
    options.insert(QStringLiteral("multiple"), false);
    options.insert(QStringLiteral("current_folder"), portalPathBytes(defaultFolder(startFolder)));

    requestFile(QStringLiteral("OpenFile"), title, options, Action::Folder, tag);
}

void PortalFilePicker::openImage(const QString &title, const QString &startFolder, const QString &tag) {
    const PortalFileFilter imagesOnly{
        tr("Images"),
        {
            {1, QStringLiteral("image/png")},
            {1, QStringLiteral("image/jpeg")},
            {1, QStringLiteral("image/webp")},
            {0, QStringLiteral("*.png")},
            {0, QStringLiteral("*.jpg")},
            {0, QStringLiteral("*.jpeg")},
            {0, QStringLiteral("*.webp")},
            {0, QStringLiteral("*.bmp")},
        },
    };
    const PortalFileFilter allFiles{tr("All files"), {{0, QStringLiteral("*")}}};

    QVariantMap options;
    options.insert(QStringLiteral("accept_label"), tr("Import"));
    options.insert(QStringLiteral("modal"), true);
    options.insert(QStringLiteral("multiple"), false);
    options.insert(QStringLiteral("current_folder"), portalPathBytes(defaultFolder(startFolder)));
    options.insert(QStringLiteral("filters"), QVariant::fromValue(PortalFileFilters{imagesOnly, allFiles}));
    options.insert(QStringLiteral("current_filter"), QVariant::fromValue(imagesOnly));

    requestFile(QStringLiteral("OpenFile"), title, options, Action::Image, tag);
}

bool PortalFilePicker::connectToRequestPath(const QString &path) {
    m_pendingPath = path;
    return QDBusConnection::sessionBus().connect(
        QStringLiteral("org.freedesktop.portal.Desktop"), m_pendingPath,
        QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
        this, SLOT(handleResponse(uint,QVariantMap)));
}

void PortalFilePicker::closePendingRequest() {
    if (m_pendingPath.isEmpty())
        return;
    // Send directly rather than through QDBusInterface, whose constructor
    // blocks on synchronous Introspect and could stall shutdown if the portal hung.
    QDBusConnection::sessionBus().send(QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.portal.Desktop"), m_pendingPath,
        QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Close")));
}

void PortalFilePicker::requestFile(const QString &method, const QString &title,
                                   QVariantMap options, Action action, const QString &tag) {
    // A request whose Response never arrives must not wedge later dialogs behind it.
    if (m_pendingAction != Action::None) {
        closePendingRequest();
        clearPending();
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusInterface portal(QStringLiteral("org.freedesktop.portal.Desktop"),
                          QStringLiteral("/org/freedesktop/portal/desktop"),
                          QStringLiteral("org.freedesktop.portal.FileChooser"),
                          bus);
    if (!portal.isValid()) {
        emit failed(tr("The XDG desktop portal file chooser is not available."));
        return;
    }

    const QString token = portalToken();
    options.insert(QStringLiteral("handle_token"), token);
    QString sender = bus.baseService().mid(1);
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    const QString predictedPath =
        QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);

    m_pendingAction = action;
    m_pendingTag = tag;
    if (!connectToRequestPath(predictedPath)) {
        clearPending();
        emit failed(tr("Could not listen for the portal file picker response."));
        return;
    }

    const int generation = ++m_pendingGeneration;
    auto *watcher = new QDBusPendingCallWatcher(
        portal.asyncCall(method, QString(), title, options), this);
    m_pendingWatcher = watcher;

    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation]() {
        QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        watcher->deleteLater();
        if (m_pendingWatcher == watcher)
            m_pendingWatcher = nullptr;

        if (generation != m_pendingGeneration || m_pendingAction == Action::None)
            return;

        if (reply.isError()) {
            clearPending();
            emit failed(tr("The portal file picker failed: %1").arg(reply.error().message()));
            return;
        }

        const QString actualPath = reply.value().path();
        if (actualPath != m_pendingPath) {
            QDBusConnection::sessionBus().disconnect(
                QStringLiteral("org.freedesktop.portal.Desktop"), m_pendingPath,
                QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                this, SLOT(handleResponse(uint,QVariantMap)));
            if (!connectToRequestPath(actualPath)) {
                clearPending();
                emit failed(tr("Could not listen for the portal file picker response."));
            }
        }
    });
}

void PortalFilePicker::handleResponse(uint response, const QVariantMap &results) {
    const Action action = m_pendingAction;
    const QString tag = m_pendingTag;
    clearPending();

    if (response != 0)
        return;

    const QStringList uris = results.value(QStringLiteral("uris")).toStringList();
    if (uris.isEmpty())
        return;

    if (action == Action::Open || action == Action::Append) {
        QList<QUrl> urls;
        urls.reserve(uris.size());
        for (const QString &uri : uris)
            urls.append(QUrl(uri));
        emit inputsSelected(urls, action == Action::Append);
        return;
    }

    const QUrl url(uris.first());
    if (action == Action::Save)
        emit saveSelected(url, tag);
    else if (action == Action::Folder)
        emit folderSelected(url, tag);
    else if (action == Action::Image)
        emit imageSelected(url, tag);
}

void PortalFilePicker::clearPending() {
    if (m_pendingWatcher) {
        m_pendingWatcher->deleteLater();
        m_pendingWatcher = nullptr;
    }
    if (!m_pendingPath.isEmpty()) {
        QDBusConnection::sessionBus().disconnect(
            QStringLiteral("org.freedesktop.portal.Desktop"), m_pendingPath,
            QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
            this, SLOT(handleResponse(uint,QVariantMap)));
    }

    m_pendingPath.clear();
    m_pendingAction = Action::None;
    m_pendingTag.clear();
}
