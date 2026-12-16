#pragma once

#include <QByteArray>
#include <QString>

// Markdown -> Qt 富文本 HTML 的无依赖渲染入口。
// 解析在调用线程完成（由调用方放到工作线程），单遍拼接，不做多次全量拷贝。
namespace MarkdownRenderer {

// 超过该字节数的文档不渲染，避免无界内存与长耗时阻塞；返回空串表示"无预览"。
constexpr int kMaxInputBytes = 2 * 1024 * 1024;

QString renderToHtml(const QByteArray& markdownUtf8);

} // namespace MarkdownRenderer
