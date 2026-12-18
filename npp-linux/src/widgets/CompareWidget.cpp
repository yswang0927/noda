#include "CompareWidget.h"
#include "EditorView.h"

#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStringList>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>
#include <Scintilla.h>
#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace {

inline sptr_t scRgb(int r, int g, int b) {
    return static_cast<sptr_t>(r | (g << 8) | (b << 16));
}

// 小于该阈值走同步路径（零延迟、测试确定性）；更大文本交给工作线程，UI 不阻塞。
constexpr size_t kAsyncThreshold = 256 * 1024;

} // namespace

CompareWidget::CompareWidget(EditorView* editorA, EditorView* editorB, bool isDark, QWidget* parent)
    : QWidget(parent)
    , _editorA(editorA)
    , _editorB(editorB)
    , _isDarkMode(isDark)
{
    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto* mainColumn = new QVBoxLayout();
    mainColumn->setContentsMargins(0, 0, 0, 0);
    mainColumn->setSpacing(0);

    auto* optionsBar = new QWidget(this);
    auto* optionsLayout = new QHBoxLayout(optionsBar);
    optionsLayout->setContentsMargins(6, 3, 6, 3);
    optionsLayout->setSpacing(12);
    _ignoreWhitespaceCheck = new QCheckBox(tr("忽略空白"), optionsBar);
    _ignoreCaseCheck = new QCheckBox(tr("忽略大小写"), optionsBar);
    optionsLayout->addWidget(_ignoreWhitespaceCheck);
    optionsLayout->addWidget(_ignoreCaseCheck);
    optionsLayout->addStretch(1);

    // 差异导航与退出按钮只属于比对视图，随 CompareWidget 一起创建/销毁，
    // 因此「只有进入比对模式后才出现」由控件生命周期天然保证。
    _nextDiffButton = new QPushButton(tr("下一个差异"), optionsBar);
    _nextDiffButton->setObjectName("btnNextDiff");
    _nextDiffButton->setEnabled(false);
    _prevDiffButton = new QPushButton(tr("上一个差异"), optionsBar);
    _prevDiffButton->setObjectName("btnPrevDiff");
    _prevDiffButton->setEnabled(false);
    _closeCompareButton = new QPushButton(tr("关闭对比"), optionsBar);
    _closeCompareButton->setObjectName("btnCloseCompare");
    optionsLayout->addWidget(_prevDiffButton);
    optionsLayout->addWidget(_nextDiffButton);
    optionsLayout->addWidget(_closeCompareButton);
    mainColumn->addWidget(optionsBar);

    // 每侧用「标题栏 + 编辑器」的纵向容器，标题宽度自然跟随分栏，拖动分隔条时同步变化。
    auto makePane = [this](EditorView* editor, const char* objectName, QLabel*& titleOut) {
        auto* pane = new QWidget(_splitter);
        auto* layout = new QVBoxLayout(pane);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        titleOut = new QLabel(pane);
        titleOut->setObjectName(QString::fromLatin1(objectName));
        titleOut->setTextInteractionFlags(Qt::TextSelectableByMouse);
        layout->addWidget(titleOut);
        layout->addWidget(editor, 1);
        return pane;
    };
    _splitter = new QSplitter(Qt::Horizontal, this);
    _splitter->addWidget(makePane(_editorA, "compareTitleA", _titleA));
    _splitter->addWidget(makePane(_editorB, "compareTitleB", _titleB));
    _splitter->setSizes({500, 500});
    mainColumn->addWidget(_splitter, 1);

    root->addLayout(mainColumn, 1);
    _miniMap = new DiffMiniMap(this);
    _miniMap->setDarkMode(isDark);
    root->addWidget(_miniMap);

    _watcher = new QFutureWatcher<Diff::DiffResult>(this);
    connect(_watcher, &QFutureWatcher<Diff::DiffResult>::finished,
            this, &CompareWidget::onDiffFinished);
    connect(_miniMap, &DiffMiniMap::navigateTo,
            this, &CompareWidget::navigateToAlignIndex);

    connect(_ignoreWhitespaceCheck, &QCheckBox::toggled, this, [this](bool checked) {
        _options.ignoreWhitespace = checked;
        refreshDiff();
    });
    connect(_ignoreCaseCheck, &QCheckBox::toggled, this, [this](bool checked) {
        _options.ignoreCase = checked;
        refreshDiff();
    });
    connect(_nextDiffButton, &QPushButton::clicked, this, [this]() { nextDiff(); });
    connect(_prevDiffButton, &QPushButton::clicked, this, [this]() { prevDiff(); });
    connect(_closeCompareButton, &QPushButton::clicked, this, [this]() {
        emit closeCompareRequested();
    });

    setupScintillaStyles(_editorA);
    setupScintillaStyles(_editorB);
    applyTitleStyles();

    connect(_editorA, &ScintillaEditBase::marginClicked,
            this, [this](Scintilla::Position pos, Scintilla::KeyMod, int margin) {
                if (margin == DIFF_ACTION_MARGIN) onMarginClicked(pos, Scintilla::KeyMod(), margin);
            });
    connect(_editorB, &ScintillaEditBase::marginClicked,
            this, [this](Scintilla::Position pos, Scintilla::KeyMod, int margin) {
                if (margin == DIFF_ACTION_MARGIN) onMarginClicked(pos, Scintilla::KeyMod(), margin);
            });

    connectScrollSignals();
    refreshDiff();
}

CompareWidget::~CompareWidget()
{
    // 异步任务不捕获 this，但 finished 回调会访问成员：析构前必须确保不再有在途回调。
    if (_watcher && _computing) {
        _watcher->cancel();
        _watcher->waitForFinished();
    }
    clearDiff();
    if (_editorA) _editorA->setParent(nullptr);
    if (_editorB) _editorB->setParent(nullptr);
}

void CompareWidget::setDarkMode(bool dark)
{
    if (_isDarkMode == dark) return;
    _isDarkMode = dark;
    setupScintillaStyles(_editorA);
    setupScintillaStyles(_editorB);
    _miniMap->setDarkMode(dark);
    applyTitleStyles();
    applyDiffVisuals();
}

void CompareWidget::applyTitleStyles()
{
    const QString style = _isDarkMode
        ? QStringLiteral("QLabel { background: #232830; color: #d6dae0; "
                         "border-bottom: 1px solid #3a4150; padding: 3px 8px; }")
        : QStringLiteral("QLabel { background: #eef1f5; color: #30363d; "
                         "border-bottom: 1px solid #d0d7de; padding: 3px 8px; }");
    if (_titleA) _titleA->setStyleSheet(style);
    if (_titleB) _titleB->setStyleSheet(style);
}

void CompareWidget::setTitles(const QString& titleA, const QString& titleB,
                              const QString& tooltipA, const QString& tooltipB)
{
    if (_titleA) {
        _titleA->setText(titleA);
        _titleA->setToolTip(tooltipA.isEmpty() ? titleA : tooltipA);
    }
    if (_titleB) {
        _titleB->setText(titleB);
        _titleB->setToolTip(tooltipB.isEmpty() ? titleB : tooltipB);
    }
}

void CompareWidget::setupScintillaStyles(EditorView* ed)
{
    if (!ed) return;

    // 确保 Marker 边栏可见（保留已有书签掩码，再叠加比对标记）。
    ed->send(SCI_SETMARGINTYPEN, 1, SC_MARGIN_SYMBOL);
    ed->send(SCI_SETMARGINMASKN, 1, ed->send(SCI_GETMARGINMASKN, 1) |
             (sptr_t(1) << MARK_DIFF_ADDED) | (sptr_t(1) << MARK_DIFF_REMOVED) |
             (sptr_t(1) << MARK_DIFF_MODIFIED) | (sptr_t(1) << MARK_DIFF_MOVED) |
             (sptr_t(1) << MARK_DIFF_LINE_ADD) | (sptr_t(1) << MARK_DIFF_LINE_REMOVE) |
             (sptr_t(1) << MARK_DIFF_LINE_MODIFY));
    ed->send(SCI_SETMARGINWIDTHN, 1, 16);

    // margin 3：差异替换的点击热区（独立 margin，避开书签/折叠）。
    // 不再渲染箭头图标——三角形看起来像按钮却从未绑定可见图标，用户点击无反应。
    // 保留可点击边距：点击任意差异块行仍可触发副本内替换。
    ed->send(SCI_SETMARGINTYPEN, DIFF_ACTION_MARGIN, SC_MARGIN_SYMBOL);
    ed->send(SCI_SETMARGINMASKN, DIFF_ACTION_MARGIN, 0);
    ed->send(SCI_SETMARGINSENSITIVEN, DIFF_ACTION_MARGIN, 1);
    ed->send(SCI_SETMARGINWIDTHN, DIFF_ACTION_MARGIN, 18);

    // 移动行改用整行背景色块标识（与新增绿/删除红/修改蓝的 IDEA 风格一致），
    // 不再用 SC_MARK_ARROW 三角形——那会被误认为可点击按钮。
    ed->send(SCI_MARKERDEFINE, MARK_DIFF_LINE_ADD, SC_MARK_BACKGROUND);
    ed->send(SCI_MARKERDEFINE, MARK_DIFF_LINE_REMOVE, SC_MARK_BACKGROUND);
    ed->send(SCI_MARKERDEFINE, MARK_DIFF_LINE_MODIFY, SC_MARK_BACKGROUND);
    ed->send(SCI_MARKERDEFINE, MARK_DIFF_MOVED, SC_MARK_BACKGROUND);

    ed->send(SCI_MARKERDEFINE, MARK_DIFF_ADDED, SC_MARK_PLUS);

    ed->send(SCI_MARKERDEFINE, MARK_DIFF_REMOVED, SC_MARK_MINUS);
    // 修改行用 ≠ 字符标记，比圆角矩形语义明确：两侧内容不相等。
    // SC_MARK_CHARACTER + Unicode 码点（U+2260）是 Scintilla 支持的字符 marker。
    ed->send(SCI_MARKERDEFINE, MARK_DIFF_MODIFIED, SC_MARK_CHARACTER + 0x2260);

    if (_isDarkMode) {
        // 整行背景：绿=新增、红=删除、蓝=修改（IDEA 风格色块）。
        ed->send(SCI_MARKERSETBACK, MARK_DIFF_LINE_ADD, scRgb(28, 74, 38));
        ed->send(SCI_MARKERSETBACK, MARK_DIFF_LINE_REMOVE, scRgb(92, 32, 32));
        ed->send(SCI_MARKERSETBACK, MARK_DIFF_LINE_MODIFY, scRgb(38, 62, 92));
        ed->send(SCI_MARKERSETFORE, MARK_DIFF_ADDED, scRgb(80, 220, 80));
        ed->send(SCI_MARKERSETBACK, MARK_DIFF_ADDED, scRgb(25, 75, 30));
        ed->send(SCI_MARKERSETFORE, MARK_DIFF_REMOVED, scRgb(240, 80, 80));
        ed->send(SCI_MARKERSETBACK, MARK_DIFF_REMOVED, scRgb(85, 25, 25));
        ed->send(SCI_MARKERSETFORE, MARK_DIFF_MODIFIED, scRgb(240, 180, 60));
        ed->send(SCI_MARKERSETBACK, MARK_DIFF_MODIFIED, scRgb(80, 65, 20));
        ed->send(SCI_MARKERSETFORE, MARK_DIFF_MOVED, scRgb(170, 130, 240));
        ed->send(SCI_MARKERSETBACK, MARK_DIFF_MOVED, scRgb(60, 45, 95));
    } else {
        ed->send(SCI_MARKERSETBACK, MARK_DIFF_LINE_ADD, scRgb(214, 248, 220));
        ed->send(SCI_MARKERSETBACK, MARK_DIFF_LINE_REMOVE, scRgb(255, 222, 222));
        ed->send(SCI_MARKERSETBACK, MARK_DIFF_LINE_MODIFY, scRgb(220, 236, 255));
        ed->send(SCI_MARKERSETFORE, MARK_DIFF_ADDED, scRgb(34, 139, 34));
        ed->send(SCI_MARKERSETBACK, MARK_DIFF_ADDED, scRgb(215, 250, 215));
        ed->send(SCI_MARKERSETFORE, MARK_DIFF_REMOVED, scRgb(178, 34, 34));
        ed->send(SCI_MARKERSETBACK, MARK_DIFF_REMOVED, scRgb(255, 225, 225));
        ed->send(SCI_MARKERSETFORE, MARK_DIFF_MODIFIED, scRgb(200, 120, 0));
        ed->send(SCI_MARKERSETBACK, MARK_DIFF_MODIFIED, scRgb(255, 245, 200));
        ed->send(SCI_MARKERSETFORE, MARK_DIFF_MOVED, scRgb(120, 70, 200));
        ed->send(SCI_MARKERSETBACK, MARK_DIFF_MOVED, scRgb(235, 225, 255));
    }

    ed->send(SCI_INDICSETSTYLE, INDIC_DIFF_CHAR, INDIC_ROUNDBOX);
    ed->send(SCI_INDICSETFORE, INDIC_DIFF_CHAR, _isDarkMode ? scRgb(255, 215, 0) : scRgb(220, 120, 0));
    ed->send(SCI_INDICSETALPHA, INDIC_DIFF_CHAR, 90);
    ed->send(SCI_INDICSETOUTLINEALPHA, INDIC_DIFF_CHAR, 160);

    ed->send(SCI_ANNOTATIONSETVISIBLE, ANNOTATION_BOXED);
}

void CompareWidget::clearScintillaVisuals(EditorView* ed)
{
    if (!ed) return;
    for (int marker : {MARK_DIFF_ADDED, MARK_DIFF_REMOVED, MARK_DIFF_MODIFIED, MARK_DIFF_MOVED,
                       MARK_DIFF_LINE_ADD, MARK_DIFF_LINE_REMOVE, MARK_DIFF_LINE_MODIFY}) {
        ed->send(SCI_MARKERDELETEALL, marker);
    }
    ed->send(SCI_ANNOTATIONCLEARALL);
    ed->send(SCI_ANNOTATIONSETVISIBLE, ANNOTATION_HIDDEN);
    const auto len = ed->send(SCI_GETLENGTH);
    if (len > 0) {
        ed->send(SCI_SETINDICATORCURRENT, INDIC_DIFF_CHAR);
        ed->send(SCI_INDICATORCLEARRANGE, 0, len);
    }
}

void CompareWidget::clearDiff()
{
    clearScintillaVisuals(_editorA);
    clearScintillaVisuals(_editorB);
    _diffLineIndices.clear();
    _currentDiffIndex = -1;
}

void CompareWidget::refreshDiff()
{
    ++_generation; // 使在途异步结果失效
    _computing = false;
    clearDiff();
    if (!_editorA || !_editorB) return;

    // 工作线程不能读 Scintilla 内部缓冲（主线程可能修改），这里做一次拷贝；
    // 小文本走同步路径，连这次拷贝也省掉（直接 string_view）。
    const std::string_view viewA = _editorA->currentTextView();
    const std::string_view viewB = _editorB->currentTextView();
    const Diff::DiffOptions opt = _options;

    if (viewA.size() + viewB.size() <= kAsyncThreshold) {
        publishResult(Diff::DiffEngine::computeDiff(viewA, viewB, opt));
        return;
    }

    const std::string textA(viewA);
    const std::string textB(viewB);
    _computing = true;
    emit diffComputing(true);
    _watcher->setFuture(QtConcurrent::run(
        [textA = std::move(textA), textB = std::move(textB), opt]() -> Diff::DiffResult {
            return Diff::DiffEngine::computeDiff(textA, textB, opt);
        }));
}

void CompareWidget::onDiffFinished()
{
    if (!_computing || _watcher->isCanceled()) return;
    _computing = false;
    emit diffComputing(false);
    publishResult(_watcher->result());
}

void CompareWidget::publishResult(Diff::DiffResult result)
{
    _diffResult = std::move(result);
    const int linesA = static_cast<int>(_editorA ? _editorA->send(SCI_GETLINECOUNT) : 0);
    const int linesB = static_cast<int>(_editorB ? _editorB->send(SCI_GETLINECOUNT) : 0);
    _alignment = Diff::DiffEngine::computeAlignment(_diffResult, linesA, linesB);

    applyDiffVisuals();
    _miniMap->setAlignment(_alignment);

    // 无差异时禁用导航按钮；异步比对完成后同样会走到这里刷新状态。
    const bool hasDiff = !_diffLineIndices.empty();
    _nextDiffButton->setEnabled(hasDiff);
    _prevDiffButton->setEnabled(hasDiff);

    if (!_diffLineIndices.empty()) {
        _currentDiffIndex = 0;
        // 进入比对即定位到首个差异，与状态栏显示的 1/N 一致；
        // 否则视图停在第 0 行，首次点「下一个差异」视觉上像没反应。
        gotoAlignIndex(_diffLineIndices.front());
        emit diffNavigated(1, static_cast<int>(_diffLineIndices.size()));
    } else {
        emit diffNavigated(0, 0);
    }
}

void CompareWidget::applyDiffVisuals()
{
    if (!_editorA || !_editorB) return;

    // 幂等：先清掉上一次的 marker / annotation / indicator（主题切换会重入本函数）。
    clearScintillaVisuals(_editorA);
    clearScintillaVisuals(_editorB);

    for (const auto& diff : _diffResult.lines) {
        if (diff.consumed) continue;
        if (diff.type == Diff::ChangeType::Added) {
            if (diff.lineB >= 0) {
                _editorB->send(SCI_MARKERADD, diff.lineB, MARK_DIFF_ADDED);
                _editorB->send(SCI_MARKERADD, diff.lineB, MARK_DIFF_LINE_ADD);
            }
        } else if (diff.type == Diff::ChangeType::Removed) {
            if (diff.lineA >= 0) {
                _editorA->send(SCI_MARKERADD, diff.lineA, MARK_DIFF_REMOVED);
                _editorA->send(SCI_MARKERADD, diff.lineA, MARK_DIFF_LINE_REMOVE);
            }
        } else if (diff.type == Diff::ChangeType::Modified) {
            if (diff.lineA >= 0) {
                _editorA->send(SCI_MARKERADD, diff.lineA, MARK_DIFF_MODIFIED);
                _editorA->send(SCI_MARKERADD, diff.lineA, MARK_DIFF_LINE_MODIFY);
                const auto lineStart = _editorA->send(SCI_POSITIONFROMLINE, diff.lineA);
                _editorA->send(SCI_SETINDICATORCURRENT, INDIC_DIFF_CHAR);
                for (const auto& rng : diff.intraA) {
                    _editorA->send(SCI_INDICATORFILLRANGE, lineStart + rng.start, rng.length);
                }
            }
            if (diff.lineB >= 0) {
                _editorB->send(SCI_MARKERADD, diff.lineB, MARK_DIFF_MODIFIED);
                _editorB->send(SCI_MARKERADD, diff.lineB, MARK_DIFF_LINE_MODIFY);
                const auto lineStart = _editorB->send(SCI_POSITIONFROMLINE, diff.lineB);
                _editorB->send(SCI_SETINDICATORCURRENT, INDIC_DIFF_CHAR);
                for (const auto& rng : diff.intraB) {
                    _editorB->send(SCI_INDICATORFILLRANGE, lineStart + rng.start, rng.length);
                }
            }
        } else if (diff.type == Diff::ChangeType::Moved) {
            if (diff.lineA >= 0) _editorA->send(SCI_MARKERADD, diff.lineA, MARK_DIFF_MOVED);
            if (diff.lineB >= 0) _editorB->send(SCI_MARKERADD, diff.lineB, MARK_DIFF_MOVED);
        }
    }

    // Annotation 视觉占位行：alignment 行号单调递增，线性累积（无需 std::map）。
    // 首行之前的占位无法用「某行下方的 annotation」表达，跳过。
    std::vector<std::pair<int, int>> blanksA;
    std::vector<std::pair<int, int>> blanksB;
    auto appendBlank = [](std::vector<std::pair<int, int>>& out, int line) {
        if (line < 0) return;
        if (!out.empty() && out.back().first == line) ++out.back().second;
        else out.push_back({line, 1});
    };

    int lastA = -1;
    int lastB = -1;
    _diffLineIndices.clear();

    for (size_t i = 0; i < _alignment.size(); ++i) {
        const auto& item = _alignment[i];
        if (item.type != Diff::ChangeType::Unchanged) {
            _diffLineIndices.push_back(static_cast<int>(i));
        }
        if (item.lineA >= 0) lastA = item.lineA;
        else appendBlank(blanksA, lastA);
        if (item.lineB >= 0) lastB = item.lineB;
        else appendBlank(blanksB, lastB);
    }

    // Scintilla 的 annotation 行数 = '\n' 个数 + 1；count 个占位只需 count-1 个换行。
    for (const auto& [line, count] : blanksA) {
        const std::string anno(static_cast<size_t>(qMax(0, count - 1)), '\n');
        _editorA->send(SCI_ANNOTATIONSETTEXT, line, reinterpret_cast<sptr_t>(anno.c_str()));
    }
    for (const auto& [line, count] : blanksB) {
        const std::string anno(static_cast<size_t>(qMax(0, count - 1)), '\n');
        _editorB->send(SCI_ANNOTATIONSETTEXT, line, reinterpret_cast<sptr_t>(anno.c_str()));
    }

    _editorA->send(SCI_ANNOTATIONSETVISIBLE, ANNOTATION_BOXED);
    _editorB->send(SCI_ANNOTATIONSETVISIBLE, ANNOTATION_BOXED);
}

// 按 alignment 把文档行号互相映射：占位行不会产生新的文档行号，
// 因此 A 的第 N 行应与「同对齐行」上的 B 行一起滚动，而不是照搬滚动条 value。
int CompareWidget::alignedLineBForLineA(int lineA) const {
    int lastB = -1;
    for (const auto& item : _alignment) {
        if (item.lineB >= 0) lastB = item.lineB;
        if (item.lineA >= lineA) return item.lineB >= 0 ? item.lineB : lastB;
    }
    return lastB;
}

int CompareWidget::alignedLineAForLineB(int lineB) const {
    int lastA = -1;
    for (const auto& item : _alignment) {
        if (item.lineA >= 0) lastA = item.lineA;
        if (item.lineB >= lineB) return item.lineA >= 0 ? item.lineA : lastA;
    }
    return lastA;
}

void CompareWidget::connectScrollSignals()
{
    if (!_editorA || !_editorB) return;

    auto* vsbA = _editorA->verticalScrollBar();
    auto* vsbB = _editorB->verticalScrollBar();
    auto* hsbA = _editorA->horizontalScrollBar();
    auto* hsbB = _editorB->horizontalScrollBar();

    connect(vsbA, &QScrollBar::valueChanged, this, [this](int) {
        if (!_isSyncingScroll) syncVerticalFromA();
    });
    connect(vsbB, &QScrollBar::valueChanged, this, [this](int) {
        if (!_isSyncingScroll) syncVerticalFromB();
    });

    connect(hsbA, &QScrollBar::valueChanged, this, [this](int val) {
        if (_isSyncingScroll || !_editorB) return;
        _isSyncingScroll = true;
        QSignalBlocker blocker(_editorB->horizontalScrollBar());
        _editorB->horizontalScrollBar()->setValue(val);
        _isSyncingScroll = false;
    });
    connect(hsbB, &QScrollBar::valueChanged, this, [this](int val) {
        if (_isSyncingScroll || !_editorA) return;
        _isSyncingScroll = true;
        QSignalBlocker blocker(_editorA->horizontalScrollBar());
        _editorA->horizontalScrollBar()->setValue(val);
        _isSyncingScroll = false;
    });
}

void CompareWidget::syncVerticalFromA()
{
    if (_isSyncingScroll || !_editorA || !_editorB || _alignment.empty()) return;
    // SCI_GET/SETFIRSTVISIBLELINE 操作的是 display line（含 annotation 占位），
    // 而 alignment 映射的是 document line，必须先转换，否则错位。
    const int topADisplay = static_cast<int>(_editorA->send(SCI_GETFIRSTVISIBLELINE));
    const int topADoc = static_cast<int>(_editorA->send(SCI_DOCLINEFROMVISIBLE, topADisplay));
    const int topBDoc = alignedLineBForLineA(topADoc);
    if (topBDoc < 0) return;
    const int topBDisplay = static_cast<int>(_editorB->send(SCI_VISIBLEFROMDOCLINE, topBDoc));
    _isSyncingScroll = true;
    QSignalBlocker blocker(_editorB->verticalScrollBar());
    _editorB->send(SCI_SETFIRSTVISIBLELINE, topBDisplay);
    _isSyncingScroll = false;
}

void CompareWidget::syncVerticalFromB()
{
    if (_isSyncingScroll || !_editorA || !_editorB || _alignment.empty()) return;
    const int topBDisplay = static_cast<int>(_editorB->send(SCI_GETFIRSTVISIBLELINE));
    const int topBDoc = static_cast<int>(_editorB->send(SCI_DOCLINEFROMVISIBLE, topBDisplay));
    const int topADoc = alignedLineAForLineB(topBDoc);
    if (topADoc < 0) return;
    const int topADisplay = static_cast<int>(_editorA->send(SCI_VISIBLEFROMDOCLINE, topADoc));
    _isSyncingScroll = true;
    QSignalBlocker blocker(_editorA->verticalScrollBar());
    _editorA->send(SCI_SETFIRSTVISIBLELINE, topADisplay);
    _isSyncingScroll = false;
}

void CompareWidget::scrollEditorToDocLine(EditorView* editor, int docLine)
{
    if (!editor || docLine < 0) return;
    // 比对视图有 annotation 占位行，display line ≠ document line，必须先转换。
    // SCI_ENSUREVISIBLE 只展开折叠、不滚动；SCI_GOTOLINE 只做「必要时最小滚动」。
    // 用 SETFIRSTVISIBLELINE 把差异行显式置顶，再 GOTOLINE + SCROLLCARET
    // （与项目内 EditorView::goToLine() 的成功模式一致），确保视图真正跳到差异行。
    const sptr_t displayLine = editor->send(SCI_VISIBLEFROMDOCLINE,
                                            static_cast<uptr_t>(docLine));
    editor->send(SCI_SETFIRSTVISIBLELINE, displayLine);
    editor->send(SCI_GOTOLINE, docLine);
    editor->send(SCI_SCROLLCARET);
}

void CompareWidget::gotoAlignIndex(int alignIndex)
{
    if (alignIndex < 0 || alignIndex >= static_cast<int>(_alignment.size())) return;
    const auto& item = _alignment[static_cast<size_t>(alignIndex)];

    // 导航期间阻断滚动同步：两侧各自跳到对齐行，避免中间态互相触发同步。
    _isSyncingScroll = true;
    QSignalBlocker blockA(_editorA ? _editorA->verticalScrollBar() : nullptr);
    QSignalBlocker blockB(_editorB ? _editorB->verticalScrollBar() : nullptr);

    scrollEditorToDocLine(_editorA, item.lineA);
    scrollEditorToDocLine(_editorB, item.lineB);

    _isSyncingScroll = false;
}

void CompareWidget::navigateToAlignIndex(int alignIndex)
{
    if (_diffLineIndices.empty()) return;
    const auto it = std::lower_bound(_diffLineIndices.begin(), _diffLineIndices.end(), alignIndex);
    int pos = static_cast<int>(it - _diffLineIndices.begin());
    if (pos > 0 && (it == _diffLineIndices.end() ||
                    std::abs(_diffLineIndices[static_cast<size_t>(pos - 1)] - alignIndex)
                        <= std::abs(_diffLineIndices[static_cast<size_t>(std::min(pos, static_cast<int>(_diffLineIndices.size()) - 1))] - alignIndex))) {
        --pos;
    }
    _currentDiffIndex = std::clamp(pos, 0, static_cast<int>(_diffLineIndices.size()) - 1);
    gotoAlignIndex(_diffLineIndices[static_cast<size_t>(_currentDiffIndex)]);
    emit diffNavigated(_currentDiffIndex + 1, static_cast<int>(_diffLineIndices.size()));
}

void CompareWidget::nextDiff()
{
    if (_diffLineIndices.empty()) return;
    _currentDiffIndex = (_currentDiffIndex + 1) % static_cast<int>(_diffLineIndices.size());
    gotoAlignIndex(_diffLineIndices[static_cast<size_t>(_currentDiffIndex)]);
    emit diffNavigated(_currentDiffIndex + 1, static_cast<int>(_diffLineIndices.size()));
}

void CompareWidget::prevDiff()
{
    if (_diffLineIndices.empty()) return;
    _currentDiffIndex = (_currentDiffIndex - 1 + static_cast<int>(_diffLineIndices.size())) %
                        static_cast<int>(_diffLineIndices.size());
    gotoAlignIndex(_diffLineIndices[static_cast<size_t>(_currentDiffIndex)]);
    emit diffNavigated(_currentDiffIndex + 1, static_cast<int>(_diffLineIndices.size()));
}

void CompareWidget::onMarginClicked(Scintilla::Position position, Scintilla::KeyMod, int margin)
{
    if (margin != DIFF_ACTION_MARGIN || !_editorA || !_editorB || _computing) return;
    // 由点击位置确定所在编辑器与该文档行。
    const int line = static_cast<int>(_editorA->send(SCI_LINEFROMPOSITION, position));
    EditorView* target = _editorA;
    EditorView* source = _editorB;
    // 判断点击落在哪一侧：用两个编辑器的行数与位置粗判（A 与 B 行号可能不同）。
    // 更稳妥：比较 position 与 A 文档长度，超出则来自 B。
    const sptr_t lenA = _editorA->send(SCI_GETLENGTH);
    if (position > lenA) {
        target = _editorB;
        source = _editorA;
        const int posB = static_cast<int>(position - lenA - 1);
        const int lineB = static_cast<int>(_editorB->send(SCI_LINEFROMPOSITION, posB));
        replaceDiffBlock(target, source, lineB);
        return;
    }
    Q_UNUSED(line);
    replaceDiffBlock(target, source, line);
}

void CompareWidget::replaceDiffBlock(EditorView* target, EditorView* source, int line)
{
    if (!target || !source || line < 0 || _alignment.empty()) return;

    // 找点击行对应的 alignment 下标；扩成连续非 Unchanged 的差异块。
    int alignIndex = -1;
    for (size_t i = 0; i < _alignment.size(); ++i) {
        const auto& item = _alignment[i];
        const int tLine = (target == _editorA) ? item.lineA : item.lineB;
        if (tLine == line) { alignIndex = static_cast<int>(i); break; }
    }
    if (alignIndex < 0) return;

    int first = alignIndex;
    int last = alignIndex;
    while (first > 0 && _alignment[static_cast<size_t>(first - 1)].type != Diff::ChangeType::Unchanged) --first;
    while (last + 1 < static_cast<int>(_alignment.size()) &&
           _alignment[static_cast<size_t>(last + 1)].type != Diff::ChangeType::Unchanged) ++last;

    // 收集源侧有效行的文本，确定目标侧要替换的行区间。
    QStringList sourceLines;
    int targetFirst = -1;
    int targetLast = -1;
    for (int i = first; i <= last; ++i) {
        const auto& item = _alignment[static_cast<size_t>(i)];
        const int sLine = (source == _editorA) ? item.lineA : item.lineB;
        const int tLine = (target == _editorA) ? item.lineA : item.lineB;
        if (sLine >= 0) {
            const sptr_t start = source->send(SCI_POSITIONFROMLINE, sLine);
            const sptr_t length = source->send(SCI_LINELENGTH, sLine);
            QByteArray buf(static_cast<int>(length) + 1, '\0');
            source->send(SCI_GETLINE, sLine, reinterpret_cast<sptr_t>(buf.data()));
            buf.chop(1);
            while (buf.endsWith('\r') || buf.endsWith('\n')) buf.chop(1);
            sourceLines.append(QString::fromUtf8(buf));
        }
        if (tLine >= 0) {
            if (targetFirst < 0) targetFirst = tLine;
            targetLast = tLine;
        }
    }
    if (sourceLines.isEmpty() || targetFirst < 0) return;

    // 副本内替换：临时解除只读，按目标行区间替换为源侧文本；Scintilla 保留撤销。
    const sptr_t replaceStart = target->send(SCI_POSITIONFROMLINE, targetFirst);
    const sptr_t replaceEnd = target->send(SCI_POSITIONFROMLINE, targetLast + 1);
    const sptr_t len = target->send(SCI_GETLENGTH);
    const sptr_t end = replaceEnd > replaceStart && replaceEnd <= len ? replaceEnd : len;
    const QByteArray payload = sourceLines.join(QLatin1Char('\n')).toUtf8() + '\n';

    const bool wasReadOnly = target->isReadOnly();
    target->setReadOnly(false);
    target->send(SCI_SETTARGETRANGE, replaceStart, end);
    target->sends(SCI_REPLACETARGET, static_cast<sptr_t>(payload.size()), payload.constData());
    if (wasReadOnly) target->setReadOnly(true);

    refreshDiff();
    emit diffReplaceNotice(tr("已替换差异块（仅影响比对视图，不写回文件）"));
}
