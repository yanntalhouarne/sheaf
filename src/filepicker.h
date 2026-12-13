#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QUrl>

// Abstract file dialog interface so tests can inject a fake picker without D-Bus.
// Pattern adapted from Omacut (https://github.com/omacom/omacut), MIT License.
class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    ~FilePicker() override = default;

    virtual void openInputs(bool append, const QString &startFolder = {}) = 0;
    virtual void savePdf(const QUrl &suggestedUrl, const QString &title,
                         const QString &acceptLabel, const QString &tag) = 0;
    virtual void chooseFolder(const QString &title, const QString &startFolder, const QString &tag) = 0;
    virtual void openImage(const QString &title, const QString &startFolder, const QString &tag) = 0;

signals:
    void inputsSelected(const QList<QUrl> &urls, bool append);
    void saveSelected(const QUrl &url, const QString &tag);
    void folderSelected(const QUrl &url, const QString &tag);
    void imageSelected(const QUrl &url, const QString &tag);
    void failed(const QString &message);
};
