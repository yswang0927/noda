#pragma once

#include <QByteArray>
#include <QString>

// 把 Markdown 导出为完整 HTML 网页或 PDF 文件。仅导出调用方传入的当前文档内容。
namespace MarkdownExporter {

// 固定浅色主题；保留原始 HTML 与图片，供浏览器正确渲染。
// baseDir 为相对路径图片的基准目录（通常取 Markdown 文件所在目录）。
// 失败返回 false，error 非空时给出原因。
bool exportHtml(const QByteArray& markdownUtf8, const QString& outPath, QString* error = nullptr,
                const QString& baseDir = QString());

// A4 纵向 PDF；走富文本分页。失败返回 false 并给出原因。
bool exportPdf(const QByteArray& markdownUtf8, const QString& outPath, QString* error = nullptr,
               const QString& baseDir = QString());

// 导出为 960px 宽的无损 PNG 位图；高度按内容自适应，不截断。
bool exportPng(const QByteArray& markdownUtf8, const QString& outPath, QString* error = nullptr,
               const QString& baseDir = QString());

// 若路径的文件名部分没有后缀，则追加 defaultSuffix（如 "html"/"pdf"/"png"）。
// 空路径、已有后缀、隐藏文件保持原样；目录名含点不影响判断。
QString withDefaultSuffix(const QString& path, const QString& defaultSuffix);

} // namespace MarkdownExporter
