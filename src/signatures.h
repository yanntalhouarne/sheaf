#pragma once

#include <QColor>
#include <QImage>
#include <QList>
#include <QObject>
#include <QPointF>
#include <QQuickImageProvider>
#include <QQuickPaintedItem>
#include <QString>
#include <QVariantList>
#include <QVector>

struct SavedSignature {
    QString name;
    QString path;
    bool readOnly = false; // True for signatures discovered from ~/.local/share/signed
    qreal aspect = 2.8;
};

// Manages locally saved transparent PNG signatures in ~/.local/share/sheaf/signatures
// and also discovers existing signatures from ~/.local/share/signed so users don't
// have to recreate them.
class SignatureLibrary : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList signatures READ signatures NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY changed)

public:
    explicit SignatureLibrary(const QString &directory = {}, bool scanSigned = true, QObject *parent = nullptr);

    QString directory() const { return m_dir; }
    QVariantList signatures() const;
    int revision() const { return m_revision; }
    bool isEmpty() const { return m_items.isEmpty(); }
    QString firstSignatureName() const;

    QImage image(const QString &name) const;
    qreal aspect(const QString &name) const;

    // Save a transparent ink PNG cropped tightly to its non-transparent pixels.
    bool saveImage(const QString &name, const QImage &image, QString *error = nullptr);
    // Import a photo/scan of a signature, removing light paper background cleanly.
    bool importFromFile(const QString &name, const QString &imagePath, qreal threshold = 0.28, QString *error = nullptr);
    // Render a typed italic/script signature into a tightly cropped transparent PNG.
    bool createTyped(const QString &name, const QString &text, const QColor &ink, QString *error = nullptr);
    Q_INVOKABLE bool removeSignature(const QString &name);
    void reload();

    // Shared pure helpers (tested directly in unit tests).
    static QImage extractInkFromPaper(const QImage &source, qreal threshold = 0.28);
    static QImage cropToInk(const QImage &image, int padding = 10);

signals:
    void changed();

private:
    static QString sanitizeName(const QString &name);

    QString m_dir;
    bool m_scanSigned = true;
    QList<SavedSignature> m_items;
    int m_revision = 1;
};

// Exposes saved signatures to QML as `image://signatures/<name>`.
class SignatureImageProvider final : public QQuickImageProvider {
public:
    explicit SignatureImageProvider(const SignatureLibrary *library);
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
    const SignatureLibrary *m_library = nullptr;
};

// Smooth freehand drawing canvas for capturing mouse/trackpad signatures.
class SignaturePad : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(bool empty READ empty NOTIFY emptyChanged)
    Q_PROPERTY(QColor inkColor READ inkColor WRITE setInkColor NOTIFY inkColorChanged)

public:
    explicit SignaturePad(QQuickItem *parent = nullptr);

    bool empty() const { return m_strokes.isEmpty(); }
    QColor inkColor() const { return m_inkColor; }
    void setInkColor(const QColor &color);

    Q_INVOKABLE void clear();
    Q_INVOKABLE void beginStroke(qreal x, qreal y);
    Q_INVOKABLE void addPoint(qreal x, qreal y);
    Q_INVOKABLE void endStroke();
    QImage renderImage() const;

    void paint(QPainter *painter) override;

signals:
    void emptyChanged();
    void inkColorChanged();

private:
    QList<QVector<QPointF>> m_strokes;
    QColor m_inkColor{QStringLiteral("#111827")};
};
