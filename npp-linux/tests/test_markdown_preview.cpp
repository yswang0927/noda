#include "test_markdown_preview.h"
#include "utils/MarkdownRenderer.h"
#include "MainWindow.h"
#include "TabManager.h"
#include "dialogs/ShortcutManager.h"
#include "widgets/MarkdownPreviewDock.h"

#include <QtTest>
#include <QApplication>
#include <QAction>
#include <QByteArray>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QString>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextTable>
#include <QTextTableFormat>

namespace {

QString render(const char* src) {
    return MarkdownRenderer::renderToHtml(QByteArray(src));
}

bool writeFile(const QString& path, const QByteArray& data) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    return f.write(data) == data.size();
}

QAction* previewToggleAction(QWidget* root) {
    const auto actions = root->findChildren<QAction*>();
    for (QAction* action : actions) {
        if (action->isCheckable() &&
            ShortcutManager::cleanActionText(action->text()) == QStringLiteral("Markdown 预览")) {
            return action;
        }
    }
    return nullptr;
}

QVector<QAction*> previewToggleActions(QWidget* root) {
    QVector<QAction*> result;
    for (QAction* action : root->findChildren<QAction*>()) {
        if (action->isCheckable() &&
            ShortcutManager::cleanActionText(action->text()) == QStringLiteral("Markdown 预览")) {
            result.append(action);
        }
    }
    return result;
}

} // namespace

void TestMarkdownPreview::rendersHeadingsAndInlineStyles() {
    const QString html = render("# 标题\n\n正文 **粗体** *斜体* `代码`。\n");
    QVERIFY2(html.contains(QStringLiteral("<h1>标题</h1>")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("<strong>粗体</strong>")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("<em>斜体</em>")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("<code>代码</code>")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("<p>")), qPrintable(html));

    const QString levels = render("## 二\n### 三\n#### 四\n##### 五\n###### 六\n");
    QVERIFY(levels.contains(QStringLiteral("<h2>二</h2>")));
    QVERIFY(levels.contains(QStringLiteral("<h3>三</h3>")));
    QVERIFY(levels.contains(QStringLiteral("<h6>六</h6>")));
}

void TestMarkdownPreview::escapesRawHtmlAndCode() {
    const QString html = render("# <script>alert(1)</script>\n\n`<b>x</b>`\n\n```cpp\nif (a < b && c > d) {}\n```\n");
    QVERIFY2(!html.contains(QStringLiteral("<script")), "原始 HTML 不得穿透到富文本");
    QVERIFY2(!html.contains(QStringLiteral("<b>x</b>")), "行内代码中的标签必须转义");
    QVERIFY2(html.contains(QStringLiteral("&lt;script&gt;")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("&lt;b&gt;x&lt;/b&gt;")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("&lt;")), "代码块中的小于号必须转义");
    QVERIFY2(html.contains(QStringLiteral("&amp;")), "与号必须转义，避免实体注入");
    QVERIFY2(html.contains(QStringLiteral("<pre><code")), qPrintable(html));

    const QString attr = render("[x](https://example.com/a?b=1&c=2)\n");
    QVERIFY2(attr.contains(QStringLiteral("&amp;")), "href 属性中的 & 必须转义");
}

void TestMarkdownPreview::rendersLinksSafely() {
    const QString html = render("[好链接](https://example.com) [坏链接](javascript:alert(1)) "
                                "[邮件](mailto:a@b.com) ![图片](https://example.com/x.png)\n");
    QVERIFY2(html.contains(QStringLiteral("href=\"https://example.com\"")), qPrintable(html));
    QVERIFY2(!html.contains(QStringLiteral("href=\"javascript:")), "javascript: 链接必须被剔除");
    QVERIFY2(html.contains(QStringLiteral("href=\"mailto:a@b.com\"")), qPrintable(html));
    QVERIFY2(!html.contains(QStringLiteral("<img")), "图片应降级为文本，避免外部资源加载");
    QVERIFY2(html.contains(QStringLiteral("图片")), "图片 alt 文本应保留");
}

void TestMarkdownPreview::rendersGfmExtensions() {
    const QString html = render("| 列1 | 列2 |\n| --- | ---: |\n| a | b |\n\n"
                                "- [x] 完成\n- [ ] 待办\n\n~~旧文本~~\n");
    QVERIFY2(html.contains(QStringLiteral("<table")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("<th")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("type=\"checkbox\"")), "任务列表必须渲染复选框");
    QVERIFY2(html.contains(QStringLiteral("checked")), "已完成任务必须勾选");
    QVERIFY2(html.contains(QStringLiteral("<del>旧文本</del>")), qPrintable(html));
}

void TestMarkdownPreview::tableBordersAreMerged() {
    MarkdownPreviewDock dock;
    auto* browser = dock.findChild<QTextBrowser*>();
    QVERIFY(browser);
    dock.setHtml(render("| a | b |\n| --- | --- |\n| 1 | 2 |\n"));

    QTextCursor cursor(browser->document());
    cursor.movePosition(QTextCursor::Start);
    QTextTable* table = nullptr;
    do {
        if (cursor.currentTable()) {
            table = cursor.currentTable();
            break;
        }
    } while (cursor.movePosition(QTextCursor::NextBlock));
    QVERIFY2(table, "表格必须被 QTextDocument 解析为 QTextTable");
    QCOMPARE(table->format().cellSpacing(), 0.0);
}

void TestMarkdownPreview::rendersBlockStructures() {
    const QString html = render("> 引用\n\n- 一\n- 二\n\n1. 第一\n2. 第二\n\n```\n纯代码\n```\n\n---\n");
    QVERIFY2(html.contains(QStringLiteral("<blockquote>")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("<ul>")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("<ol")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("<li>")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("<pre><code")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("<hr>")), qPrintable(html));
}

void TestMarkdownPreview::handlesSoftAndHardBreaks() {
    const QString html = render("第一行\n第二行  \n第三行\n");
    QVERIFY2(html.contains(QStringLiteral("<br>")), "两个空格结尾必须是硬换行");
    const QString plain = render("第一行\n第二行\n");
    QVERIFY2(!plain.contains(QStringLiteral("<br>")), "软换行不应产生 <br>");
}

void TestMarkdownPreview::rejectsOversizedInput() {
    const QByteArray big(static_cast<int>(MarkdownRenderer::kMaxInputBytes) + 1, 'a');
    QVERIFY2(MarkdownRenderer::renderToHtml(big).isEmpty(), "超过上限的文档必须拒绝渲染");
    const QByteArray within(static_cast<int>(MarkdownRenderer::kMaxInputBytes), 'a');
    QVERIFY2(!MarkdownRenderer::renderToHtml(within).isEmpty(), "上限内的文档必须正常渲染");
}

void TestMarkdownPreview::emptyInputReturnsEmptyHtml() {
    QVERIFY(MarkdownRenderer::renderToHtml(QByteArray()).isEmpty());
}

void TestMarkdownPreview::rendersLargeDocumentWithinBudget() {
    QByteArray input(1024 * 1024, 'a');
    input.prepend("# 标题\n\n");
    QElapsedTimer timer;
    timer.start();
    const QString html = MarkdownRenderer::renderToHtml(input);
    QVERIFY2(!html.isEmpty(), "1 MiB 文档应在上限内正常渲染");
    QVERIFY2(timer.elapsed() < 800, "单遍解析 1 MiB 不应超过 800ms（防止退化回二次复杂度）");
}

void TestMarkdownPreview::exportOptionsKeepRawHtmlAndImages() {
    const QByteArray src =
        "<div class=\"note\">原始 HTML</div>\n\n"
        "![替代文字](https://example.com/a.png \"图片标题\")\n\n"
        "[危险](javascript:alert(1))\n";
    const MarkdownRenderer::RenderOptions options{true, true};
    const QString html = MarkdownRenderer::renderToHtml(src, options);
    QVERIFY2(html.contains(QStringLiteral("<div class=\"note\">原始 HTML</div>")),
             "导出选项必须保留原始 HTML");
    QVERIFY2(html.contains(QStringLiteral("<img")), "导出选项必须输出 img 标签");
    QVERIFY2(html.contains(QStringLiteral("src=\"https://example.com/a.png\"")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("alt=\"替代文字\"")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("title=\"图片标题\"")), qPrintable(html));
    QVERIFY2(!html.contains(QStringLiteral("javascript:")), "危险链接在任何选项下都必须过滤");
}

void TestMarkdownPreview::defaultOptionsKeepPreviewSafety() {
    const QByteArray src = "<div class=\"note\">原始 HTML</div>\n\n![替代文字](https://example.com/a.png)\n";
    const QString html = MarkdownRenderer::renderToHtml(src);
    QVERIFY2(!html.contains(QStringLiteral("<div class=\"note\">")), "预览仍须转义原始 HTML");
    QVERIFY2(!html.contains(QStringLiteral("<img")), "预览仍须把图片降级为 alt 文本");
    QVERIFY2(html.contains(QStringLiteral("替代文字")), qPrintable(html));
}

void TestMarkdownPreview::dataImageAllowedButOtherDataMimeRejected() {
    const MarkdownRenderer::RenderOptions options{true, true};
    const QString img = MarkdownRenderer::renderToHtml(
        QByteArray("![图](data:image/png;base64,AAAA)"), options);
    QVERIFY2(img.contains(QStringLiteral("<img")), "data:image 必须渲染为 img");
    QVERIFY2(img.contains(QStringLiteral("data:image/png;base64,AAAA")), qPrintable(img));

    const QString other = MarkdownRenderer::renderToHtml(
        QByteArray("[脚本](data:text/html;base64,AAAA)"), options);
    QVERIFY2(!other.contains(QStringLiteral("href=\"data:")), "非图片 data: 链接必须过滤");
}

void TestMarkdownPreview::localImagePathsInlinedAsDataUri() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QImage image(8, 8, QImage::Format_RGB32);
    image.fill(Qt::red);
    const QString relPath = dir.filePath("pic.png");
    QVERIFY(image.save(relPath, "PNG"));

    MarkdownRenderer::RenderOptions options{false, true, dir.path()};
    const QString rel = MarkdownRenderer::renderToHtml(
        QByteArray("![图](./pic.png)"), options);
    QVERIFY2(rel.contains(QStringLiteral("<img")), "相对路径图片应输出 img");
    QVERIFY2(rel.contains(QStringLiteral("src=\"data:image/png;base64,")), qPrintable(rel));

    // 绝对路径：baseDir 为空时直接按绝对路径读取。
    options.baseDir.clear();
    const QByteArray md = QByteArray("![图](") + relPath.toUtf8() + QByteArray(")");
    const QString absImg = MarkdownRenderer::renderToHtml(md, options);
    QVERIFY2(absImg.contains(QStringLiteral("src=\"data:image/png;base64,")), qPrintable(absImg));
}

void TestMarkdownPreview::previewRendersLocalImage() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QImage red(60, 60, QImage::Format_RGB32);
    red.fill(QColor(220, 20, 20));
    QVERIFY(red.save(dir.filePath("pic.png"), "PNG"));

    const QString mdPath = dir.filePath("doc.md");
    QVERIFY(writeFile(mdPath, "![红块](./pic.png)\n"));

    MainWindow window;
    window.resize(1200, 800);
    window.show();
    window.openFile(mdPath);

    auto* dock = window.findChild<MarkdownPreviewDock*>();
    QVERIFY(dock);
    QAction* action = previewToggleAction(&window);
    QVERIFY(action);
    action->trigger();

    auto* browser = dock->findChild<QTextBrowser*>();
    QVERIFY(browser);
    QTRY_VERIFY_WITH_TIMEOUT(browser->document()->toHtml().contains(QStringLiteral("data:image")), 3000);

    // 直接从浏览器 viewport 采样像素，确认图片真正被绘制。
    QImage snapshot(browser->viewport()->size(), QImage::Format_RGB32);
    snapshot.fill(Qt::white);
    browser->viewport()->render(&snapshot);
    bool hasRed = false;
    for (int y = 0; y < snapshot.height() && !hasRed; ++y) {
        for (int x = 0; x < snapshot.width(); ++x) {
            const QColor c = snapshot.pixelColor(x, y);
            if (c.red() > 150 && c.green() < 80 && c.blue() < 80) {
                hasRed = true;
                break;
            }
        }
    }
    QVERIFY2(hasRed, "预览区必须真正绘制本地图片，不能只剩 alt 文本");
}

void TestMarkdownPreview::imageTagHasResponsiveWidthStyle() {
    const QString html = MarkdownRenderer::renderToHtml(
        QByteArray("![图](data:image/png;base64,AAAA)"), MarkdownRenderer::RenderOptions{false, true});
    QVERIFY2(html.contains(QStringLiteral("max-width:100%")),
             "img 必须带 max-width:100% 才能在窄预览窗口自适应");
    QVERIFY2(html.contains(QStringLiteral("<img")), qPrintable(html));
}

void TestMarkdownPreview::previewImageFitsViewportWidth() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QImage wide(1000, 80, QImage::Format_RGB32);
    wide.fill(Qt::blue);
    QVERIFY(wide.save(dir.filePath("wide.png"), "PNG"));
    const QString mdPath = dir.filePath("doc.md");
    QVERIFY(writeFile(mdPath, "![宽图](./wide.png)\n"));

    MainWindow window;
    window.resize(700, 600);
    window.show();
    window.openFile(mdPath);
    auto* dock = window.findChild<MarkdownPreviewDock*>();
    QVERIFY(dock);
    QAction* action = previewToggleAction(&window);
    QVERIFY(action);
    action->trigger();
    auto* browser = dock->findChild<QTextBrowser*>();
    QVERIFY(browser);
    QTRY_VERIFY_WITH_TIMEOUT(browser->document()->toHtml().contains(QStringLiteral("data:image")), 3000);

    // 图片的原尺寸 1000px 远超预览视口；文档布局宽度不得溢出视口（无横向滚动）。
    qApp->processEvents();
    const int docWidth = static_cast<int>(browser->document()->size().width());
    const int viewWidth = browser->viewport()->width();
    QVERIFY2(docWidth <= viewWidth + 20,
             qPrintable(QStringLiteral("文档宽 %1，视口宽 %2，图片应自适应").arg(docWidth).arg(viewWidth)));

    // 拉宽 dock 后，图片应跟随变宽（双向适配，不卡在缩小后的尺寸）。
    window.resizeDocks({dock}, {500}, Qt::Horizontal);
    qApp->processEvents();
    QTRY_VERIFY_WITH_TIMEOUT(browser->document()->size().width() > docWidth + 40, 1000);
}

void TestMarkdownPreview::dockStartsHiddenAndActionTogglesIt() {
    MainWindow window;
    window.show();
    auto* dock = window.findChild<MarkdownPreviewDock*>();
    QVERIFY2(dock, "MainWindow 必须挂载 Markdown 预览 dock");
    QCOMPARE(dock->objectName(), QStringLiteral("markdownPreviewDock"));
    QVERIFY2(dock->isHidden(), "预览 dock 默认应隐藏，不占用编辑空间");

    QAction* action = previewToggleAction(&window);
    QVERIFY2(action, "必须有可勾选的「Markdown 预览」动作");
    QVERIFY(!action->isChecked());
    action->trigger();
    QVERIFY(dock->isVisible());
    QVERIFY(action->isChecked());

    action->trigger();
    QVERIFY(dock->isHidden());
    QVERIFY(!action->isChecked());
}

void TestMarkdownPreview::dockOpensAtHalfWindowWidth() {
    MainWindow window;
    window.resize(1200, 800);
    window.show();
    auto* dock = window.findChild<MarkdownPreviewDock*>();
    QVERIFY(dock);
    QAction* action = previewToggleAction(&window);
    QVERIFY(action);
    action->trigger();
    QVERIFY(dock->isVisible());

    // 打开后 dock 应占据窗口宽度的一半左右（允许边框/最小宽度带来的少量偏差）。
    // resizeDocks 需等布局事件循环处理，用 QTRY 等待。
    const int expected = window.width() / 2;
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(dock->width() - expected) <= 40, 1000);
}

void TestMarkdownPreview::closingDockUnchecksActions() {
    MainWindow window;
    window.show();
    auto* dock = window.findChild<MarkdownPreviewDock*>();
    QVERIFY(dock);
    QAction* action = previewToggleAction(&window);
    QVERIFY(action);

    action->trigger();
    QVERIFY(dock->isVisible());
    const QVector<QAction*> toggles = previewToggleActions(&window);
    QVERIFY2(toggles.size() >= 2, "菜单与工具栏都应存在预览开关");
    for (QAction* toggle : toggles) {
        QVERIFY2(toggle->isChecked(), "打开预览后所有开关都应选中");
    }

    // 模拟点击 dock 头部关闭按钮：dock 隐藏后，所有开关必须回到未选中。
    dock->close();
    QVERIFY(!dock->isVisible());
    for (QAction* toggle : toggles) {
        QVERIFY2(!toggle->isChecked(), "关闭 dock 后开关必须取消选中，不能残留高亮");
    }
}

void TestMarkdownPreview::previewFollowsMarkdownAndClearsOnOtherLanguage() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString mdPath = dir.filePath("sample.md");
    const QString cppPath = dir.filePath("sample.cpp");
    QVERIFY(writeFile(mdPath, "# 测试标题\n\n正文 **粗体**。\n"));
    QVERIFY(writeFile(cppPath, "int main() { return 0; }\n"));

    MainWindow window;
    window.show();
    window.openFile(mdPath);
    auto* dock = window.findChild<MarkdownPreviewDock*>();
    QVERIFY(dock);
    QAction* action = previewToggleAction(&window);
    QVERIFY(action);
    action->trigger();

    auto* browser = dock->findChild<QTextBrowser*>();
    QVERIFY(browser);
    QTRY_VERIFY_WITH_TIMEOUT(browser->toPlainText().contains(QStringLiteral("测试标题")), 3000);
    QVERIFY(browser->toPlainText().contains(QStringLiteral("粗体")));

    window.openFile(cppPath);
    QTRY_VERIFY_WITH_TIMEOUT(!browser->toHtml().contains(QStringLiteral("测试标题")), 3000);
    QVERIFY2(browser->toPlainText().contains(QStringLiteral("Markdown")),
             "非 Markdown 文档必须给出明确提示而非残留旧预览");
}

void TestMarkdownPreview::oversizedMarkdownShowsHint() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("huge.md");
    const QByteArray big(static_cast<int>(MarkdownRenderer::kMaxInputBytes) + 1, 'a');
    QVERIFY(writeFile(path, big));

    MainWindow window;
    window.show();
    window.openFile(path);
    auto* dock = window.findChild<MarkdownPreviewDock*>();
    QVERIFY(dock);
    QAction* action = previewToggleAction(&window);
    QVERIFY(action);
    action->trigger();

    auto* browser = dock->findChild<QTextBrowser*>();
    QVERIFY(browser);
    QTRY_VERIFY_WITH_TIMEOUT(browser->toPlainText().contains(QStringLiteral("10 MiB")), 3000);
    QVERIFY2(!browser->toPlainText().startsWith(QStringLiteral("aaaa")),
             "超限文档不得进入渲染链路");
}
