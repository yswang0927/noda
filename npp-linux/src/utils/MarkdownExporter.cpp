#include "MarkdownExporter.h"
#include "MarkdownRenderer.h"
#include "MarkdownImageFitter.h"

#include <QFileInfo>
#include <QDir>
#include <QImage>
#include <QPainter>
#include <QPrinter>
#include <QSaveFile>
#include <QTextDocument>
#include <QPageSize>
#include <QPageLayout>

namespace MarkdownExporter {
namespace {

// 浏览器标准浅色 CSS：完整网页用，补齐 Qt 富文本子集缺失的 border-collapse 等规则。
const char* const kWebLightCss =
    "html { background-color: #ffffff; }"
    "body { max-width: 900px; margin: 32px auto; padding: 0 24px; color: #24292f;"
    "       font-family: -apple-system, 'Segoe UI', 'Noto Sans CJK SC', sans-serif;"
    "       font-size: 15px; line-height: 1.6; }"
    "h1,h2,h3,h4,h5,h6 { color: #0d1117; line-height: 1.3; }"
    "a { color: #0969da; }"
    "code { background-color: #f0f2f5; color: #8250df; padding: 2px 5px; border-radius: 3px;"
    "       font-family: ui-monospace, Menlo, Consolas, monospace; }"
    "pre { background-color: #f6f8fa; padding: 12px 16px; overflow-x: auto;"
    "      font-family: ui-monospace, Menlo, Consolas, monospace; }"
    "pre code { background-color: transparent; padding: 0; color: #24292f; }"
    "blockquote { border-left: 3px solid #c8d1da; padding-left: 12px; margin-left: 0; color: #57606a; }"
    "table { border-collapse: collapse; }"
    "th,td { border: 1px solid #d0d7de; padding: 6px 10px; }"
    "th { background-color: #eef1f4; }"
    "hr { border: none; border-top: 1px solid #d0d7de; }"
    "img { max-width: 100%; }";

// Qt 富文本 CSS 子集：仅供 QTextDocument 打印为 PDF 使用（与预览浅色样式一致）。
const char* const kDocLightCss =
    "body, p, li, td, th { color: #24292f; }"
    "h1, h2, h3, h4, h5, h6 { color: #0d1117; }"
    "a { color: #0969da; }"
    "code { background-color: #f0f2f5; color: #8250df; }"
    "pre { background-color: #f6f8fa; padding: 8px; }"
    "blockquote { border-left: 3px solid #c8d1da; padding-left: 12px; margin-left: 0; color: #57606a; }"
    "th, td { border: 1px solid #d0d7de; padding: 4px 8px; }"
    "th { background-color: #eef1f4; }"
    "hr { border: none; border-top: 1px solid #d0d7de; }";

void setError(QString* error, const QString& message) {
    if (error) *error = message;
}

QString withDefaultSuffixImpl(const QString& path, const QString& defaultSuffix) {
    if (path.isEmpty() || defaultSuffix.isEmpty()) return path;
    const QFileInfo info(path);
    const QString fileName = info.fileName();
    if (fileName.isEmpty()) return path;
    // 已有后缀（含 .hidden 这种被 Qt 视作后缀的情形）保持原样，尊重用户输入。
    if (!info.suffix().isEmpty()) return path;
    return path + QLatin1Char('.') + defaultSuffix;
}

bool checkInput(const QByteArray& markdownUtf8, QString* error) {
    if (markdownUtf8.isEmpty()) {
        setError(error, QStringLiteral("没有可导出的 Markdown 内容。"));
        return false;
    }
    if (markdownUtf8.size() > static_cast<qsizetype>(MarkdownRenderer::kMaxInputBytes)) {
        setError(error, QStringLiteral("文档超过 10 MiB，无法导出。"));
        return false;
    }
    return true;
}

} // namespace

QString withDefaultSuffix(const QString& path, const QString& defaultSuffix) {
    return withDefaultSuffixImpl(path, defaultSuffix);
}

bool exportHtml(const QByteArray& markdownUtf8, const QString& outPath, QString* error,
                const QString& baseDir) {
    if (!checkInput(markdownUtf8, error)) return false;

    const MarkdownRenderer::RenderOptions options{true, true, baseDir};
    const QString body = MarkdownRenderer::renderToHtml(markdownUtf8, options);
    if (body.isEmpty()) {
        setError(error, QStringLiteral("Markdown 渲染失败。"));
        return false;
    }

    const QString html =
        QStringLiteral("<!DOCTYPE html>\n<html lang=\"zh-CN\">\n<head>\n"
                       "<meta charset=\"UTF-8\">\n"
                       "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
                       "<title>Noda Markdown 导出</title>\n"
                       "<style>") +
        QString::fromLatin1(kWebLightCss) +
        QStringLiteral("</style>\n</head>\n<body>\n") + body +
        QStringLiteral("\n</body>\n</html>\n");

    QSaveFile file(outPath);
    if (!file.open(QIODevice::WriteOnly)) {
        setError(error, QStringLiteral("无法写入文件：") + outPath);
        return false;
    }
    file.write(html.toUtf8());
    if (!file.commit()) {
        setError(error, QStringLiteral("保存文件失败：") + outPath);
        return false;
    }
    return true;
}

bool exportPdf(const QByteArray& markdownUtf8, const QString& outPath, QString* error,
               const QString& baseDir) {
    if (!checkInput(markdownUtf8, error)) return false;

    // 导出需要图片：QTextDocument 原生支持 data:image/ 内联图片。原始 HTML 仍不开放。
    const MarkdownRenderer::RenderOptions options{false, true, baseDir};
    const QString body = MarkdownRenderer::renderToHtml(markdownUtf8, options);
    if (body.isEmpty()) {
        setError(error, QStringLiteral("Markdown 渲染失败。"));
        return false;
    }

    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(outPath);
    printer.setPageSize(QPageSize(QPageSize::A4));
    printer.setPageOrientation(QPageLayout::Portrait);

    // A4 纵向可用宽约 190mm（96dpi 下约 718px）；按此宽度收敛图片，避免大图溢出页面。
    constexpr int kA4ContentWidth = 718;
    QTextDocument doc;
    doc.setDefaultStyleSheet(QString::fromLatin1(kDocLightCss));
    doc.setHtml(body);
    doc.setTextWidth(kA4ContentWidth);
    MarkdownImageFitter::fitImages(&doc, kA4ContentWidth - doc.documentMargin() * 2);
    doc.print(&printer);

    if (!QFile::exists(outPath)) {
        setError(error, QStringLiteral("PDF 写入失败：") + outPath);
        return false;
    }
    return true;
}

bool exportPng(const QByteArray& markdownUtf8, const QString& outPath, QString* error,
               const QString& baseDir) {
    if (!checkInput(markdownUtf8, error)) return false;

    const MarkdownRenderer::RenderOptions options{false, true, baseDir};
    const QString body = MarkdownRenderer::renderToHtml(markdownUtf8, options);
    if (body.isEmpty()) {
        setError(error, QStringLiteral("Markdown 渲染失败。"));
        return false;
    }

    constexpr int kImageWidth = 960;
    QTextDocument doc;
    doc.setDefaultStyleSheet(QString::fromLatin1(kDocLightCss));
    doc.setHtml(body);
    doc.setTextWidth(kImageWidth);
    MarkdownImageFitter::fitImages(&doc, kImageWidth - doc.documentMargin() * 2);

    // 高度按内容自适应；PNG 无损，文字边缘不会有 JPG 有损压缩带来的模糊伪影。
    const int height = qMax(1, static_cast<int>(doc.size().height()) + 16);
    QImage image(kImageWidth, height, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    doc.drawContents(&painter);
    painter.end();

    if (!image.save(outPath, "PNG")) {
        setError(error, QStringLiteral("图片写入失败：") + outPath);
        return false;
    }
    return true;
}

} // namespace MarkdownExporter
