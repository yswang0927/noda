#include "test_markdown_exporter.h"
#include "utils/MarkdownExporter.h"
#include "utils/MarkdownRenderer.h"

#include "MainWindow.h"
#include "dialogs/ShortcutManager.h"

#include <QtTest>
#include <QByteArray>
#include <QFile>
#include <QImage>
#include <QMenu>
#include <QString>
#include <QTemporaryDir>
#include <QToolButton>

namespace {

bool readAll(const QString& path, QByteArray& out) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    out = f.readAll();
    return true;
}

} // namespace

void TestMarkdownExporter::exportsCompleteHtmlWithRawHtmlAndImages() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("out.html");
    const QByteArray markdown =
        "# 标题\n\n<span class=\"mark\">原始 HTML</span>\n\n"
        "![图片](https://example.com/a.png)\n";

    QString error;
    QVERIFY2(MarkdownExporter::exportHtml(markdown, path, &error), qPrintable(error));

    QByteArray bytes;
    QVERIFY(readAll(path, bytes));
    const QString html = QString::fromUtf8(bytes);
    QVERIFY2(html.contains(QStringLiteral("<!DOCTYPE html>")), "必须是完整网页");
    QVERIFY2(html.contains(QStringLiteral("<meta charset=\"UTF-8\">")), "必须声明 UTF-8");
    QVERIFY2(html.contains(QStringLiteral("<style>")), "必须内嵌浅色样式");
    QVERIFY2(html.contains(QStringLiteral("background-color: #ffffff")), "固定浅色主题");
    QVERIFY2(html.contains(QStringLiteral("<h1>标题</h1>")), qPrintable(html));
    QVERIFY2(html.contains(QStringLiteral("<span class=\"mark\">原始 HTML</span>")),
             "原始 HTML 必须在网页中保留");
    QVERIFY2(html.contains(QStringLiteral("<img")), "图片必须渲染为 img 标签");
}

void TestMarkdownExporter::exportsPdfWithA4Portrait() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("out.pdf");
    QString error;
    QVERIFY2(MarkdownExporter::exportPdf("# 标题\n\n正文\n", path, &error), qPrintable(error));
    QVERIFY(QFile::exists(path));

    QByteArray bytes;
    QVERIFY(readAll(path, bytes));
    QVERIFY2(bytes.size() > 100, "PDF 不应是空文件");
    QVERIFY2(bytes.startsWith("%PDF"), "必须是 PDF 文件");
}

void TestMarkdownExporter::rejectsOversizedDocument() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("huge.html");
    const QByteArray big(static_cast<int>(MarkdownRenderer::kMaxInputBytes) + 1, 'a');

    QString error;
    QVERIFY(!MarkdownExporter::exportHtml(big, path, &error));
    QVERIFY2(!error.isEmpty(), "超限必须给出原因");
    QVERIFY(!QFile::exists(path));
}

void TestMarkdownExporter::exportsPngWithFixedWidthAndAutoHeight() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString shortPath = dir.filePath("short.png");
    const QString longPath = dir.filePath("long.png");

    QString error;
    QVERIFY2(MarkdownExporter::exportPng("# 标题\n\n正文\n", shortPath, &error), qPrintable(error));
    QByteArray shortBytes;
    QVERIFY(readAll(shortPath, shortBytes));
    QVERIFY2(shortBytes.startsWith(QByteArray::fromHex("89504e470d0a1a0a")), "必须是 PNG 文件");
    QImage shortImage(shortPath);
    QVERIFY2(!shortImage.isNull(), "PNG 必须可解码");
    QCOMPARE(shortImage.width(), 960);

    // 高度随内容自适应：更多段落应生成更高的图片。
    QByteArray longText;
    for (int i = 0; i < 30; ++i) {
        longText += "第 " + QByteArray::number(i) + " 段正文内容。\n\n";
    }
    QVERIFY2(MarkdownExporter::exportPng(longText, longPath, &error), qPrintable(error));
    QImage longImage(longPath);
    QVERIFY2(!longImage.isNull(), "长文档 PNG 必须可解码");
    QCOMPARE(longImage.width(), 960);
    QVERIFY2(longImage.height() > shortImage.height(), "高度必须随内容增长，不得截断");
}

void TestMarkdownExporter::mainWindowExportsCurrentDocumentAsImage() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString mdPath = dir.filePath("doc.md");
    QFile f(mdPath);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("# 图片导出测试\n\n正文\n");
    f.close();

    MainWindow window;
    window.show();
    window.openFile(mdPath);

    const QString imgPath = dir.filePath("export.png");
    QString error;
    QVERIFY2(window.exportMarkdownImage(imgPath, &error), qPrintable(error));
    QVERIFY(QFile::exists(imgPath));
    QByteArray bytes;
    QVERIFY(readAll(imgPath, bytes));
    QVERIFY(bytes.startsWith(QByteArray::fromHex("89504e470d0a1a0a")));
}

void TestMarkdownExporter::addsDefaultSuffixWhenMissing() {
    using MarkdownExporter::withDefaultSuffix;
    QCOMPARE(withDefaultSuffix(QStringLiteral("/tmp/doc"), QStringLiteral("html")),
             QStringLiteral("/tmp/doc.html"));
    QCOMPARE(withDefaultSuffix(QStringLiteral("/tmp/doc.pdf"), QStringLiteral("html")),
             QStringLiteral("/tmp/doc.pdf"));
    // 目录名含点不能误判为后缀；QFileInfo 把 .hidden 视为已有后缀，保持原样。
    QCOMPARE(withDefaultSuffix(QStringLiteral("/tmp/a.b/doc"), QStringLiteral("pdf")),
             QStringLiteral("/tmp/a.b/doc.pdf"));
    QCOMPARE(withDefaultSuffix(QStringLiteral("/tmp/.hidden"), QStringLiteral("pdf")),
             QStringLiteral("/tmp/.hidden"));
    QCOMPARE(withDefaultSuffix(QString(), QStringLiteral("html")), QString());
}

void TestMarkdownExporter::eyeButtonDropdownHasExportActions() {
    MainWindow window;
    auto* button = window.findChild<QToolButton*>(QStringLiteral("toolMarkdownPreviewButton"));
    QVERIFY2(button, "eye 预览按钮必须是带下拉菜单的 QToolButton");
    QMenu* menu = button->menu();
    QVERIFY2(menu, "eye 按钮必须挂有下拉菜单");

    bool htmlFound = false;
    bool pdfFound = false;
    bool imageFound = false;
    for (QAction* action : menu->actions()) {
        const QString text = action->text();
        if (ShortcutManager::cleanActionText(text) == QStringLiteral("导出 HTML")) htmlFound = true;
        if (ShortcutManager::cleanActionText(text) == QStringLiteral("导出 PDF")) pdfFound = true;
        if (ShortcutManager::cleanActionText(text) == QStringLiteral("导出图片")) imageFound = true;
    }
    QVERIFY2(htmlFound, "下拉菜单必须含「导出 HTML」");
    QVERIFY2(pdfFound, "下拉菜单必须含「导出 PDF」");
    QVERIFY2(imageFound, "下拉菜单必须含「导出图片」");
}

void TestMarkdownExporter::mainWindowExportsCurrentDocument() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString mdPath = dir.filePath("doc.md");
    QFile f(mdPath);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("# 导出测试\n\n正文\n");
    f.close();

    MainWindow window;
    window.show();
    window.openFile(mdPath);

    const QString htmlPath = dir.filePath("export.html");
    QString error;
    QVERIFY2(window.exportMarkdown(htmlPath, false, &error), qPrintable(error));
    QVERIFY(QFile::exists(htmlPath));

    // 非 Markdown 文档必须拒绝导出。
    const QString txtPath = dir.filePath("doc.cpp");
    QFile f2(txtPath);
    QVERIFY(f2.open(QIODevice::WriteOnly));
    f2.write("int main() { return 0; }\n");
    f2.close();
    window.openFile(txtPath);
    const QString badPath = dir.filePath("bad.html");
    QVERIFY(!window.exportMarkdown(badPath, false, &error));
    QVERIFY2(!error.isEmpty(), "非 Markdown 文档必须给出原因");
}
