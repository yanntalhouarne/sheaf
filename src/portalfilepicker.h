#pragma once

#include <QVariantMap>

#include "filepicker.h"

class QDBusPendingCallWatcher;

// Native XDG desktop portal file chooser over D-Bus.
// Adapted from Omacut's PortalFilePicker (https://github.com/omacom/omacut),
// Copyright (c) David Heinemeier Hansson, MIT License.
class PortalFilePicker : public FilePicker {
    Q_OBJECT

public:
    explicit PortalFilePicker(QObject *parent = nullptr);
    ~PortalFilePicker() override;

    void openInputs(bool append, const QString &startFolder = {}) override;
    void savePdf(const QUrl &suggestedUrl, const QString &title,
                 const QString &acceptLabel, const QString &tag) override;
    void chooseFolder(const QString &title, const QString &startFolder, const QString &tag) override;
    void openImage(const QString &title, const QString &startFolder, const QString &tag) override;

private slots:
    void handleResponse(uint response, const QVariantMap &results);

private:
    enum class Action {
        None,
        Open,
        Append,
        Save,
        Folder,
        Image
    };

    void requestFile(const QString &method, const QString &title,
                     QVariantMap options, Action action, const QString &tag = {});
    bool connectToRequestPath(const QString &path);
    void clearPending();
    void closePendingRequest();

    QString m_pendingPath;
    Action m_pendingAction = Action::None;
    QString m_pendingTag;
    int m_pendingGeneration = 0;
    QDBusPendingCallWatcher *m_pendingWatcher = nullptr;
};
