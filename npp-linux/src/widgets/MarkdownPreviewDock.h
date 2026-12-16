#pragma once

#include <QDockWidget>
#include <QString>

class QTextBrowser;

// 右侧 Markdown 预览停靠窗：只负责展示，不持有文档数据。
class MarkdownPreviewDock : public QDockWidget {
    Q_OBJECT
public:
    explicit MarkdownPreviewDock(QWidget* parent = nullptr);

    void setHtml(const QString& html);
    void showMessage(const QString& message);
    void applyTheme(bool dark);
};
