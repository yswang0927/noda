#include "MarkdownPreviewDock.h"

#include <QTextBrowser>
#include <QTextDocument>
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

    auto* browser = new QTextBrowser(this);
    browser->setObjectName(QStringLiteral("markdownPreviewBrowser"));
    browser->setReadOnly(true);
    browser->setOpenExternalLinks(false);
    browser->document()->setDocumentMargin(12);
    setWidget(browser);
    applyTheme(false);
}

void MarkdownPreviewDock::setHtml(const QString& html) {
    if (auto* browser = findChild<QTextBrowser*>()) {
        browser->setHtml(html);
    }
}

void MarkdownPreviewDock::showMessage(const QString& message) {
    setHtml(QStringLiteral("<p>") + message.toHtmlEscaped() + QStringLiteral("</p>"));
}

void MarkdownPreviewDock::applyTheme(bool dark) {
    if (auto* browser = findChild<QTextBrowser*>()) {
        browser->document()->setDefaultStyleSheet(
            QString::fromLatin1(dark ? kDarkStyle : kLightStyle));
    }
}
