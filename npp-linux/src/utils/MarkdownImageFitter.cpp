#include "MarkdownImageFitter.h"

#include <QBuffer>
#include <QImage>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextFormat>
#include <QUrl>
#include <QVector>

namespace MarkdownImageFitter {
namespace {

// 取图片的原始像素尺寸：优先文档资源缓存（fmt.width 可能已被上次适配改写）。
bool originalSize(QTextDocument* doc, const QTextImageFormat& fmt, double& w, double& h) {
    if (!fmt.name().isEmpty()) {
        const QVariant resource = doc->resource(QTextDocument::ImageResource, QUrl(fmt.name()));
        if (resource.isValid()) {
            const QImage image = resource.value<QImage>();
            if (!image.isNull() && image.width() > 0) {
                w = image.width();
                h = image.height();
                return true;
            }
        }
    }
    // 资源尚未加载时（独立 QTextDocument 刚 setHtml），从 data URI 直接解码尺寸。
    if (fmt.name().startsWith(QStringLiteral("data:image/"), Qt::CaseInsensitive)) {
        const int comma = fmt.name().indexOf(QLatin1Char(','));
        if (comma > 0) {
            const QByteArray decoded = QByteArray::fromBase64(fmt.name().mid(comma + 1).toLatin1());
            QImage image;
            if (image.loadFromData(decoded) && image.width() > 0) {
                w = image.width();
                h = image.height();
                return true;
            }
        }
    }
    w = fmt.width();
    h = fmt.height();
    return w > 0;
}

} // namespace

void fitImages(QTextDocument* doc, int maxWidth) {
    if (!doc || maxWidth < 32) return;

    struct ImagePos {
        int position;
        int length;
        QString name;
        double origW;
        double origH;
    };
    QVector<ImagePos> images;
    for (QTextBlock block = doc->begin(); block.isValid(); block = block.next()) {
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid()) continue;
            const QTextImageFormat fmt = fragment.charFormat().toImageFormat();
            if (!fmt.isValid()) continue;
            double w = 0;
            double h = 0;
            if (!originalSize(doc, fmt, w, h)) continue;
            images.append({fragment.position(), fragment.length(), fmt.name(), w, h});
        }
    }
    if (images.isEmpty()) return;

    // 倒序改写，避免前面的位置偏移影响后面的 fragment。
    for (auto it = images.crbegin(); it != images.crend(); ++it) {
        // 不放大超过原始尺寸，避免小图被拉伸模糊。
        const int targetW = static_cast<int>(qMin(it->origW, static_cast<double>(maxWidth)));
        if (targetW <= 0) continue;

        QTextCursor cursor(doc);
        cursor.setPosition(it->position);
        cursor.setPosition(it->position + it->length, QTextCursor::KeepAnchor);
        const QTextImageFormat current = cursor.charFormat().toImageFormat();
        if (current.isValid() && qAbs(current.width() - targetW) < 1) continue; // 无变化，避免重排

        QTextImageFormat fmt;
        fmt.setName(it->name);
        fmt.setWidth(targetW);
        if (it->origH > 0) {
            fmt.setHeight(qMax(1, static_cast<int>(it->origH * targetW / it->origW)));
        }
        cursor.setCharFormat(fmt);
    }
}

} // namespace MarkdownImageFitter
