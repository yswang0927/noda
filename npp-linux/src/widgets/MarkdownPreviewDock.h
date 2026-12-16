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

protected:
    // 监听 viewport 尺寸变化，按视口宽度收敛文档内图片尺寸（QTextDocument 只认固定像素宽）。
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void fitImagesToViewport();

    QTextBrowser* _browser{nullptr};
    bool _fittingImages{false}; // 防止 setCharFormat 触发的递归适配
};
