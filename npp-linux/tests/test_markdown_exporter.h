#pragma once

#include <QObject>

class TestMarkdownExporter : public QObject {
    Q_OBJECT
private slots:
    void exportsCompleteHtmlWithRawHtmlAndImages();
    void exportsPdfWithA4Portrait();
    void rejectsOversizedDocument();
    void eyeButtonDropdownHasExportActions();
    void mainWindowExportsCurrentDocument();
    void addsDefaultSuffixWhenMissing();
    void exportsPngWithFixedWidthAndAutoHeight();
    void mainWindowExportsCurrentDocumentAsImage();
    void pngExportRendersInlineDataImage();
    void pngExportRendersLocalRelativeImage();
    void pngExportClampsWideImageToContentWidth();
};
