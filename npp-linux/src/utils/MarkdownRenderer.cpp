#include "MarkdownRenderer.h"

#include <md4c.h>

#include <cctype>
#include <string>
#include <utility>
#include <vector>

namespace MarkdownRenderer {
namespace {

void appendEscaped(std::string& out, const MD_CHAR* text, MD_SIZE size) {
    if (!text || size == 0) return;
    out.reserve(out.size() + static_cast<size_t>(size) * 2);
    for (MD_SIZE i = 0; i < size; ++i) {
        switch (text[i]) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out.push_back(text[i]); break;
        }
    }
}

std::string attributeText(const MD_ATTRIBUTE& attr) {
    if (!attr.text || attr.size == 0) return {};
    return std::string(attr.text, attr.size);
}

// 只放行安全协议与相对链接；javascript:/data:/vbscript: 等一律降级为纯文本。
bool isSafeUrl(const std::string& raw) {
    std::string s;
    s.reserve(raw.size());
    for (char c : raw) {
        const unsigned char uc = static_cast<unsigned char>(c);
        if (uc < 0x20 || uc == 0x7f) return false;
        s.push_back(c);
    }
    const size_t first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return false;
    const size_t last = s.find_last_not_of(" \t\r\n");
    s = s.substr(first, last - first + 1);

    std::string lower;
    lower.reserve(s.size());
    for (char c : s) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    if (lower.compare(0, 7, "http://") == 0) return true;
    if (lower.compare(0, 8, "https://") == 0) return true;
    if (lower.compare(0, 7, "mailto:") == 0) return true;
    // 无冒号即相对链接 / 锚点 / 协议相对 URL，安全。
    return s.find(':') == std::string::npos;
}

const char* alignAttribute(MD_ALIGN align) {
    switch (align) {
    case MD_ALIGN_LEFT: return " align=\"left\"";
    case MD_ALIGN_CENTER: return " align=\"center\"";
    case MD_ALIGN_RIGHT: return " align=\"right\"";
    default: return "";
    }
}

// 单遍 HTML 输出器：所有回调只做追加，无中间树、无正则回溯。
class HtmlRenderer {
public:
    explicit HtmlRenderer(size_t reserveBytes) {
        const size_t cap = 8u * 1024u * 1024u;
        _out.reserve(reserveBytes < cap ? reserveBytes : cap);
    }

    std::string take() { return std::move(_out); }

    static int enterBlock(MD_BLOCKTYPE type, void* detail, void* ud) {
        static_cast<HtmlRenderer*>(ud)->onEnterBlock(type, detail);
        return 0;
    }
    static int leaveBlock(MD_BLOCKTYPE type, void* detail, void* ud) {
        static_cast<HtmlRenderer*>(ud)->onLeaveBlock(type, detail);
        return 0;
    }
    static int enterSpan(MD_SPANTYPE type, void* detail, void* ud) {
        static_cast<HtmlRenderer*>(ud)->onEnterSpan(type, detail);
        return 0;
    }
    static int leaveSpan(MD_SPANTYPE type, void* detail, void* ud) {
        static_cast<HtmlRenderer*>(ud)->onLeaveSpan(type);
        return 0;
    }
    static int onText(MD_TEXTTYPE type, const MD_CHAR* text, MD_SIZE size, void* ud) {
        static_cast<HtmlRenderer*>(ud)->onTextChunk(type, text, size);
        return 0;
    }

private:
    static unsigned headingLevel(void* detail) {
        const auto* d = static_cast<const MD_BLOCK_H_DETAIL*>(detail);
        return (d && d->level >= 1 && d->level <= 6) ? d->level : 6;
    }

    void onEnterBlock(MD_BLOCKTYPE type, void* detail) {
        switch (type) {
        case MD_BLOCK_QUOTE:
            _out += "<blockquote>";
            break;
        case MD_BLOCK_UL:
            _out += "<ul>";
            break;
        case MD_BLOCK_OL: {
            const auto* d = static_cast<const MD_BLOCK_OL_DETAIL*>(detail);
            if (d && d->start != 1) {
                _out += "<ol start=\"" + std::to_string(d->start) + "\">";
            } else {
                _out += "<ol>";
            }
            break;
        }
        case MD_BLOCK_LI: {
            _out += "<li>";
            const auto* d = static_cast<const MD_BLOCK_LI_DETAIL*>(detail);
            if (d && d->is_task) {
                _out += "<input type=\"checkbox\"";
                if (d->task_mark == 'x' || d->task_mark == 'X') {
                    _out += " checked=\"checked\"";
                }
                _out += "> ";
            }
            break;
        }
        case MD_BLOCK_HR:
            _out += "<hr>";
            break;
        case MD_BLOCK_H:
            _out += "<h" + std::to_string(headingLevel(detail)) + ">";
            break;
        case MD_BLOCK_CODE: {
            const auto* d = static_cast<const MD_BLOCK_CODE_DETAIL*>(detail);
            _out += "<pre><code";
            if (d && d->lang.text && d->lang.size) {
                _out += " class=\"language-";
                appendEscaped(_out, d->lang.text, d->lang.size);
                _out += '"';
            }
            _out += '>';
            break;
        }
        case MD_BLOCK_P:
            _out += "<p>";
            break;
        case MD_BLOCK_TABLE:
            // Qt 富文本不支持 CSS border-collapse，cellspacing="0" 才是合并边框的正确入口。
            _out += "<table cellspacing=\"0\">";
            break;
        case MD_BLOCK_THEAD:
            _out += "<thead>";
            break;
        case MD_BLOCK_TBODY:
            _out += "<tbody>";
            break;
        case MD_BLOCK_TR:
            _out += "<tr>";
            break;
        case MD_BLOCK_TH: {
            const auto* d = static_cast<const MD_BLOCK_TD_DETAIL*>(detail);
            _out += "<th";
            if (d) _out += alignAttribute(d->align);
            _out += '>';
            break;
        }
        case MD_BLOCK_TD: {
            const auto* d = static_cast<const MD_BLOCK_TD_DETAIL*>(detail);
            _out += "<td";
            if (d) _out += alignAttribute(d->align);
            _out += '>';
            break;
        }
        case MD_BLOCK_FOOTNOTE_DEF_SECTION:
            _out += "<section class=\"footnotes\">";
            break;
        case MD_BLOCK_FOOTNOTE_DEF:
            _out += "<p class=\"footnote\">";
            break;
        case MD_BLOCK_ADMONITION:
            _out += "<blockquote class=\"admonition\">";
            break;
        default:
            // DOC / HTML / BLANK 无需输出标签。
            break;
        }
    }

    void onLeaveBlock(MD_BLOCKTYPE type, void* detail) {
        switch (type) {
        case MD_BLOCK_QUOTE:
            _out += "</blockquote>";
            break;
        case MD_BLOCK_UL:
            _out += "</ul>";
            break;
        case MD_BLOCK_OL:
            _out += "</ol>";
            break;
        case MD_BLOCK_LI:
            _out += "</li>";
            break;
        case MD_BLOCK_H:
            _out += "</h" + std::to_string(headingLevel(detail)) + ">";
            break;
        case MD_BLOCK_CODE:
            _out += "</code></pre>";
            break;
        case MD_BLOCK_P:
            _out += "</p>";
            break;
        case MD_BLOCK_TABLE:
            _out += "</table>";
            break;
        case MD_BLOCK_THEAD:
            _out += "</thead>";
            break;
        case MD_BLOCK_TBODY:
            _out += "</tbody>";
            break;
        case MD_BLOCK_TR:
            _out += "</tr>";
            break;
        case MD_BLOCK_TH:
            _out += "</th>";
            break;
        case MD_BLOCK_TD:
            _out += "</td>";
            break;
        case MD_BLOCK_FOOTNOTE_DEF_SECTION:
            _out += "</section>";
            break;
        case MD_BLOCK_FOOTNOTE_DEF:
            _out += "</p>";
            break;
        case MD_BLOCK_ADMONITION:
            _out += "</blockquote>";
            break;
        default:
            break;
        }
    }

    void onEnterSpan(MD_SPANTYPE type, void* detail) {
        switch (type) {
        case MD_SPAN_EM:
            _out += "<em>";
            break;
        case MD_SPAN_STRONG:
            _out += "<strong>";
            break;
        case MD_SPAN_CODE:
            _out += "<code>";
            break;
        case MD_SPAN_DEL:
            _out += "<del>";
            break;
        case MD_SPAN_INS:
            _out += "<ins>";
            break;
        case MD_SPAN_LATEXMATH:
        case MD_SPAN_LATEXMATH_DISPLAY:
            _out += "<code>";
            break;
        case MD_SPAN_A: {
            const auto* d = static_cast<const MD_SPAN_A_DETAIL*>(detail);
            const bool safe = d && isSafeUrl(attributeText(d->href));
            _linkStack.push_back(safe);
            if (safe) {
                _out += "<a href=\"";
                appendEscaped(_out, d->href.text, d->href.size);
                _out += '"';
                if (d->title.text && d->title.size) {
                    _out += " title=\"";
                    appendEscaped(_out, d->title.text, d->title.size);
                    _out += '"';
                }
                _out += '>';
            }
            break;
        }
        case MD_SPAN_FOOTNOTE_REF: {
            const auto* d = static_cast<const MD_SPAN_FOOTNOTE_REF_DETAIL*>(detail);
            if (d) _out += "<sup>" + std::to_string(d->id) + "</sup>";
            break;
        }
        default:
            // IMG 不输出标签：alt 文本由 text 回调自然呈现，避免外部资源加载。
            break;
        }
    }

    void onLeaveSpan(MD_SPANTYPE type) {
        switch (type) {
        case MD_SPAN_EM: _out += "</em>"; break;
        case MD_SPAN_STRONG: _out += "</strong>"; break;
        case MD_SPAN_CODE: _out += "</code>"; break;
        case MD_SPAN_DEL: _out += "</del>"; break;
        case MD_SPAN_INS: _out += "</ins>"; break;
        case MD_SPAN_LATEXMATH:
        case MD_SPAN_LATEXMATH_DISPLAY: _out += "</code>"; break;
        case MD_SPAN_A: {
            const bool safe = !_linkStack.empty() && _linkStack.back();
            if (!_linkStack.empty()) _linkStack.pop_back();
            if (safe) _out += "</a>";
            break;
        }
        default: break;
        }
    }

    void onTextChunk(MD_TEXTTYPE type, const MD_CHAR* text, MD_SIZE size) {
        switch (type) {
        case MD_TEXT_NORMAL:
        case MD_TEXT_CODE:
        case MD_TEXT_LATEXMATH:
            appendEscaped(_out, text, size);
            break;
        case MD_TEXT_ENTITY:
            // md4c 已校验实体形态，原样输出才能正确解码。
            if (text && size) _out.append(text, size);
            break;
        case MD_TEXT_NULLCHAR:
            _out += "\xEF\xBF\xBD";
            break;
        case MD_TEXT_BR:
            _out += "<br>";
            break;
        case MD_TEXT_SOFTBR:
            _out += '\n';
            break;
        case MD_TEXT_HTML:
            // 已开启 MD_FLAG_NOHTML，兜底仍按文本转义，绝不原样注入。
            appendEscaped(_out, text, size);
            break;
        default:
            break;
        }
    }

    std::string _out;
    std::vector<bool> _linkStack;
};

} // namespace

QString renderToHtml(const QByteArray& markdownUtf8) {
    if (markdownUtf8.isEmpty() ||
        markdownUtf8.size() > static_cast<qsizetype>(kMaxInputBytes)) {
        return {};
    }

    HtmlRenderer renderer(static_cast<size_t>(markdownUtf8.size()) * 2);

    MD_PARSER parser{};
    parser.abi_version = 0;
    parser.flags = MD_DIALECT_GITHUB | MD_FLAG_NOHTML;
    parser.enter_block = &HtmlRenderer::enterBlock;
    parser.leave_block = &HtmlRenderer::leaveBlock;
    parser.enter_span = &HtmlRenderer::enterSpan;
    parser.leave_span = &HtmlRenderer::leaveSpan;
    parser.text = &HtmlRenderer::onText;
    parser.debug_log = nullptr;
    parser.syntax = nullptr;

    if (md_parse(markdownUtf8.constData(),
                 static_cast<MD_SIZE>(markdownUtf8.size()),
                 &parser, &renderer) != 0) {
        return {};
    }
    return QString::fromStdString(renderer.take());
}

} // namespace MarkdownRenderer
