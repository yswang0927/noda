#include "MarkdownPreviewDock.h"
#include "utils/MarkdownImageFitter.h"

#include <QEvent>
#include <QImage>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFormat>
#include <QTimer>
#include <QVector>
#include <QVBoxLayout>

namespace {

// QTextDocument 支持的富文本 CSS 子集；深浅两套都由主题入口统一注入。
const char* const kDarkStyle =
    "body, p, li, td, th { color: #d7dae0; }"
    "h1, h2, h3, h4, h5, h6 { color: #f2f4f8; }"
    "a { color: #8ab4ff; }"
    "code { background-color: #2a2f3a; color: #e6b3ff; }"
    "pre { background-color: #1e222b; padding: 8px; }"
    "blockquote { border-left: 3px solid #5b6270; padding-left: 12px; margin-left: 0; color: #aeb5c0; }"
    "th, td { border: 1px solid #3a4150; padding: 4px 8px; }"
    "th { background-color: #262b35; }"
    "hr { border: none; border-top: 1px solid #3a4150; }";

const char* const kLightStyle =
    "body, p, li, td, th { color: #24292f; }"
    "h1, h2, h3, h4, h5, h6 { color: #0d1117; }"
    "a { color: #0969da; }"
    "code { background-color: #f0f2f5; color: #8250df; }"
    "pre { background-color: #f6f8fa; padding: 8px; }"
    "blockquote { border-left: 3px solid #c8d1da; padding-left: 12px; margin-left: 0; color: #57606a; }"
    "th, td { border: 1px solid #d0d7de; padding: 4px 8px; }"
    "th { background-color: #eef1f4; }"
    "hr { border: none; border-top: 1px solid #d0d7de; }";

} // namespace

MarkdownPreviewDock::MarkdownPreviewDock(QWidget* parent)
    : QDockWidget(QStringLiteral("Markdown 预览"), parent) {
    setObjectName(QStringLiteral("markdownPreviewDock"));
    setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable);
    setMinimumWidth(220);

    _browser = new QTextBrowser(this);
    _browser->setObjectName(QStringLiteral("markdownPreviewBrowser"));
    _browser->setReadOnly(true);
    _browser->setOpenExternalLinks(false);
    _browser->document()->setDocumentMargin(12);
    _browser->viewport()->installEventFilter(this);
    setWidget(_browser);
    applyTheme(false);
}

void MarkdownPreviewDock::setHtml(const QString& html) {
    if (!_browser) return;
    _browser->setHtml(html);
    // setHtml 后布局尚未完成，延迟到下一事件循环再按视口宽度适配图片。
    QTimer::singleShot(0, this, [this]() { fitImagesToViewport(); });
}

void MarkdownPreviewDock::showMessage(const QString& message) {
    setHtml(QStringLiteral("<p>") + message.toHtmlEscaped() + QStringLiteral("</p>"));
}

void MarkdownPreviewDock::applyTheme(bool dark) {
    if (_browser) {
        _browser->document()->setDefaultStyleSheet(
            QString::fromLatin1(dark ? kDarkStyle : kLightStyle));
    }
}

bool MarkdownPreviewDock::eventFilter(QObject* watched, QEvent* event) {
    if (_browser && watched == _browser->viewport() && event->type() == QEvent::Resize) {
        QTimer::singleShot(0, this, [this]() { fitImagesToViewport(); });
    }
    return QDockWidget::eventFilter(watched, event);
}

void MarkdownPreviewDock::fitImagesToViewport() {
    if (!_browser || _fittingImages) return;
    QTextDocument* doc = _browser->document();
    const int margin = doc->documentMargin() * 2 + 4;
    const int maxWidth = _browser->viewport()->width() - margin;
    if (maxWidth < 32) return;

    _fittingImages = true;
    MarkdownImageFitter::fitImages(doc, maxWidth);
    _fittingImages = false;
}
