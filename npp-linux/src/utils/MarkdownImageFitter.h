#pragma once

#include <QTextDocument>

// 把 QTextDocument 中的图片宽度适配到给定上限，保持原始宽高比。
// QTextDocument 只认固定的 QTextImageFormat 宽度（CSS max-width 对布局无效）。
// 每次都从资源缓存读取原始像素尺寸，因此既能缩窄也能在容器变大时恢复宽度。
namespace MarkdownImageFitter {

void fitImages(QTextDocument* doc, int maxWidth);

} // namespace MarkdownImageFitter
