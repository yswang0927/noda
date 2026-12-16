#pragma once

#include <QByteArray>
#include <QString>

// Markdown -> Qt 富文本 HTML 的无依赖渲染入口。
// 解析在调用线程完成（由调用方放到工作线程），单遍拼接，不做多次全量拷贝。
namespace MarkdownRenderer {

// 超过该字节数的文档不渲染，避免无界内存与长耗时阻塞；返回空串表示"无预览"。
constexpr int kMaxInputBytes = 10 * 1024 * 1024;

// 渲染选项。默认全 false = 预览安全策略（转义原始 HTML、图片降级为 alt 文本）。
// 导出 HTML 时打开 allowRawHtml/renderImages，让浏览器能正确渲染网页与图片。
struct RenderOptions {
    bool allowRawHtml{false};
    bool renderImages{false};
    // 相对路径图片的基准目录（通常取 Markdown 文件所在目录）；为空则相对路径按当前工作目录解析。
    QString baseDir;
};

QString renderToHtml(const QByteArray& markdownUtf8);
QString renderToHtml(const QByteArray& markdownUtf8, const RenderOptions& options);

} // namespace MarkdownRenderer
