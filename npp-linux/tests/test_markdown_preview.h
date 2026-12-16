#pragma once

#include <QObject>

// Markdown 预览：渲染正确性、安全转义与性能护栏的行为基线。
class TestMarkdownPreview : public QObject {
    Q_OBJECT
private slots:
    void rendersHeadingsAndInlineStyles();
    void escapesRawHtmlAndCode();
    void rendersLinksSafely();
    void rendersGfmExtensions();
    void tableBordersAreMerged();
    void rendersBlockStructures();
    void handlesSoftAndHardBreaks();
    void rejectsOversizedInput();
    void emptyInputReturnsEmptyHtml();
    void rendersLargeDocumentWithinBudget();
    void exportOptionsKeepRawHtmlAndImages();
    void defaultOptionsKeepPreviewSafety();
    void dataImageAllowedButOtherDataMimeRejected();
    void localImagePathsInlinedAsDataUri();
    void previewRendersLocalImage();
    void imageTagHasResponsiveWidthStyle();
    void previewImageFitsViewportWidth();
    void dockStartsHiddenAndActionTogglesIt();
    void dockOpensAtHalfWindowWidth();
    void closingDockUnchecksActions();
    void previewFollowsMarkdownAndClearsOnOtherLanguage();
    void oversizedMarkdownShowsHint();
};
