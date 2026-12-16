#include "test_v108_baseline.h"
#include "utils/CodeFormatter.h"
#include "utils/JsonFormatter.h"
#include "MainWindow.h"

#include <QtTest>
#include <QAction>
#include <QKeySequence>
#include <QString>
#include <string>

namespace {

// 两个格式化引擎的共同契约：只重排空白，去掉空白后逐字节一致。
std::string stripWhitespace(const std::string& s) {
    std::string r;
    for (unsigned char c : s) {
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') r.push_back(static_cast<char>(c));
    }
    return r;
}

} // namespace

void TestV108Baseline::astyleAndJsonFormattingStillWork() {
    QVERIFY(CodeFormatter::isSupported("cpp"));
    QVERIFY(CodeFormatter::isSupported("json"));
    QVERIFY(!CodeFormatter::isSupported("normal"));

    const std::string cpp = "int main(){return 0;}";
    const std::string cppFormatted = CodeFormatter::format(cpp, "cpp");
    QVERIFY2(!cppFormatted.empty(), "AStyle 格式化必须返回结果");
    QCOMPARE(QString::fromStdString(stripWhitespace(cppFormatted)),
             QString::fromStdString(stripWhitespace(cpp)));

    const std::string json = "{\"a\":1,\"b\":[2,3]}";
    const std::string jsonFormatted = JsonFormatter::format(json);
    QVERIFY2(!jsonFormatted.empty(), "JSON 格式化必须返回结果");
    QCOMPARE(QString::fromStdString(stripWhitespace(jsonFormatted)),
             QString::fromStdString(stripWhitespace(json)));
}

void TestV108Baseline::htmlAndJsFormattingWork() {
    QVERIFY(CodeFormatter::isSupported("html"));
    QVERIFY(CodeFormatter::isSupported("javascript"));
    QVERIFY(CodeFormatter::isSupported("javascript.js"));

    // 1. JavaScript：2 空格缩进、模板字符串、正则字面量、注释、for 循环
    const std::string js =
        "function greet(name){const re=/a\\/b/gi;const msg=`hi ${name}!`;"
        "// keep comment\n"
        "for(let i=0;i<2;i++){console.log(msg,re);}return{};}";
    const std::string jsFormatted = CodeFormatter::format(js, "javascript.js");
    QVERIFY2(!jsFormatted.empty(), "JS 格式化必须返回结果");
    QCOMPARE(QString::fromStdString(stripWhitespace(jsFormatted)),
             QString::fromStdString(stripWhitespace(js)));
    QVERIFY2(jsFormatted.find("\n  const re") != std::string::npos,
             "JS 应使用 2 空格缩进");
    QVERIFY2(jsFormatted.find("`hi ${name}!`") != std::string::npos,
             "JS 模板字符串不能被破坏");
    QVERIFY2(jsFormatted.find("/a\\/b/gi") != std::string::npos,
             "JS 正则字面量不能被破坏");
    QVERIFY2(jsFormatted.find("for (let i=0; i<2; i++)") != std::string::npos ||
             jsFormatted.find("for (let i=0;i<2;i++)") != std::string::npos ||
             jsFormatted.find("for (let i = 0; i < 2; i++)") != std::string::npos ||
             jsFormatted.find("for(let i=0;i<2;i++)") != std::string::npos,
             "for 头部不应在分号处强行换行");
    QVERIFY2(jsFormatted.find("for") < jsFormatted.find("console.log") &&
             jsFormatted.find(";\n", jsFormatted.find("for")) > jsFormatted.find("console.log"),
             "for(...) 括号内的分号不能触发换行");

    // 1b. JavaScript 多行块注释 / JSDoc 对齐与换行
    const std::string jsDoc =
        "class Foo {\n"
        "/**\n"
        " * last size\n"
        " * @type {{width: number, height: number}}\n"
        " */\n"
        "_lastSize;\n"
        "}\n";
    const std::string jsDocFormatted = CodeFormatter::format(jsDoc, "javascript.js");
    QCOMPARE(QString::fromStdString(stripWhitespace(jsDocFormatted)),
             QString::fromStdString(stripWhitespace(jsDoc)));
    QVERIFY2(jsDocFormatted.find("  /**\n   * last size\n   * @type {{width: number, height: number}}\n   */\n  _lastSize;") != std::string::npos,
             "JSDoc 多行注释必须按当前缩进对齐，且 */ 后换行");

    // 1c. JavaScript 多行逗号声明 + 内嵌 JSDoc 保持换行与缩进对齐
    const std::string jsVarList =
        "var a = 1,\n"
        "    b = 2,\n"
        "    /**\n"
        "     * 参数说明\n"
        "     */\n"
        "    c = 3;\n";
    const std::string jsVarListOut = CodeFormatter::format(jsVarList, "javascript.js");
    QCOMPARE(QString::fromStdString(stripWhitespace(jsVarListOut)),
             QString::fromStdString(stripWhitespace(jsVarList)));
    QVERIFY2(jsVarListOut ==
        "var a = 1,\n"
        "  b = 2,\n"
        "  /**\n"
        "   * 参数说明\n"
        "   */\n"
        "  c = 3;\n",
        "多行逗号声明与中间 JSDoc 必须保持换行并正确缩进");

    // 1d. 回调函数体内（外层带括号）的分号必须正常换行，独立行注释不粘到 { 后
    const std::string jsCallback =
        "document.querySelector('#chooseFile').addEventListener('change', function(e) {\n"
        "    var files = e.target.files;\n"
        "    if (files.length == 0) {\n"
        "        return;\n"
        "    }\n"
        "    var file = files[0];\n"
        "    console.log(file);\n"
        "    if (file.type === 'image/png') {\n"
        "        // ...\n"
        "    }\n"
        "});\n";
    const std::string jsCallbackOut = CodeFormatter::format(jsCallback, "javascript.js");
    QCOMPARE(QString::fromStdString(stripWhitespace(jsCallbackOut)),
             QString::fromStdString(stripWhitespace(jsCallback)));
    QVERIFY2(jsCallbackOut.find("  var files = e.target.files;\n  if") != std::string::npos,
             "回调内分号后必须换行");
    QVERIFY2(jsCallbackOut.find("  var file = files[0];\n  console.log(file);\n") != std::string::npos,
             "回调内多条语句不能被合并到同一行");
    QVERIFY2(jsCallbackOut.find("{\n    // ...\n  }") != std::string::npos,
             "独立行注释必须保留在花括号下一行并正确缩进");

    // 2. HTML：2 空格缩进、void 标签、注释、<pre> 原始空白、<script> 内联 JS
    const std::string html =
        "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>Test</title></head>"
        "<body><!-- note --><div class=\"box\"><br><p>Hello</p>"
        "<pre>  keep\n    indent\n</pre>"
        "<script>function f(){return 1;}</script>"
        "</div></body></html>";
    const std::string htmlFormatted = CodeFormatter::format(html, "html");
    QVERIFY2(!htmlFormatted.empty(), "HTML 格式化必须返回结果");
    QCOMPARE(QString::fromStdString(stripWhitespace(htmlFormatted)),
             QString::fromStdString(stripWhitespace(html)));
    QVERIFY2(htmlFormatted.find("\n  <head>") != std::string::npos,
             "HTML 应使用 2 空格缩进");
    QVERIFY2(htmlFormatted.find("<pre>  keep\n    indent\n</pre>") != std::string::npos,
             "<pre> 标签内部原始空白必须原样保留");
    QVERIFY2(htmlFormatted.find("return 1;") != std::string::npos,
             "<script> 内联 JS 必须保留且格式化");
}

void TestV108Baseline::cssFormattingWorks() {
    QVERIFY(CodeFormatter::isSupported("css"));

    const std::string css =
        "/* header */\n"
        "a:hover::before{color:#fff;background:url(\"a:b.png\");}"
        "@media (min-width:768px){.box{margin:0 auto;padding:4px 8px;}}";
    const std::string cssOut = CodeFormatter::format(css, "css");
    QVERIFY2(!cssOut.empty(), "CSS 格式化必须返回结果");
    QCOMPARE(QString::fromStdString(stripWhitespace(cssOut)),
             QString::fromStdString(stripWhitespace(css)));
    QVERIFY2(cssOut.find("a:hover::before {") != std::string::npos,
             "选择器伪类冒号后不能插入空格");
    QVERIFY2(cssOut.find("\n  color: #fff;") != std::string::npos,
             "CSS 属性声明应使用 2 空格缩进且冒号后加空格");
    QVERIFY2(cssOut.find("url(\"a:b.png\")") != std::string::npos,
             "CSS 字符串内冒号不能被改动");
    QVERIFY2(cssOut.find("\n  .box {") != std::string::npos,
             "@media 内部规则应正确嵌套缩进");
}

void TestV108Baseline::mainWindowKeepsFormatActionAndDragDrop() {
    MainWindow window;
    QVERIFY2(window.acceptDrops(), "v1.0.7 的拖拽打开能力必须保留");

    bool found = false;
    const auto actions = window.findChildren<QAction*>();
    for (QAction* action : actions) {
        if (action->text().contains(QStringLiteral("代码格式化")) && !action->shortcut().isEmpty()) {
            QCOMPARE(action->shortcut(), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F));
            found = true;
        }
    }
    QVERIFY2(found, "v1.0.8 的代码格式化菜单动作必须保留且带快捷键");
}
