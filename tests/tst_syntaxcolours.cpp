#include "ui/widgets/SyntaxColours.h"

#include <QTest>

using namespace gitease::ui;

class TestSyntaxColours : public QObject {
    Q_OBJECT

private:
    /// The colour tokens of `line`'s pieces in `language`'s file, in order, each with its text.
    static QStringList pieces(const QString &fileName, const QString &line)
    {
        SyntaxColours::LineColourer colourer(SyntaxColours::definitionFor(fileName));
        KSyntaxHighlighting::State state;
        QStringList found;
        for (const SyntaxColours::Span &span : colourer.colour(line, state))
            found << line.mid(span.start, span.length) + QStringLiteral("=") + SyntaxColours::tokenFor(span.format.textStyle());
        return found;
    }

private slots:
    void knowsThePopularLanguages()
    {
        const QStringList files{
            QStringLiteral("main.c"),        QStringLiteral("Game.cpp"),     QStringLiteral("Player.cs"),
            QStringLiteral("App.java"),      QStringLiteral("Main.kt"),      QStringLiteral("View.swift"),
            QStringLiteral("server.go"),     QStringLiteral("lib.rs"),       QStringLiteral("app.js"),
            QStringLiteral("app.ts"),        QStringLiteral("Page.tsx"),     QStringLiteral("tool.py"),
            QStringLiteral("deploy.rb"),     QStringLiteral("index.php"),    QStringLiteral("init.lua"),
            QStringLiteral("player.gd"),     QStringLiteral("query.sql"),    QStringLiteral("index.html"),
            QStringLiteral("style.css"),     QStringLiteral("style.scss"),   QStringLiteral("data.json"),
            QStringLiteral("config.yaml"),   QStringLiteral("Cargo.toml"),   QStringLiteral("layout.xml"),
            QStringLiteral("README.md"),     QStringLiteral("build.sh"),     QStringLiteral("setup.ps1"),
            QStringLiteral("run.bat"),       QStringLiteral("Dockerfile"),   QStringLiteral("CMakeLists.txt"),
            QStringLiteral("Makefile"),      QStringLiteral(".gitignore"),   QStringLiteral(".gitattributes"),
            QStringLiteral("water.glsl"),    QStringLiteral("Lit.shader"),   QStringLiteral("Main.tscn"),
            QStringLiteral("Game.uproject"), QStringLiteral("Hero.prefab"),  QStringLiteral("App.vue"),
            QStringLiteral("main.dart"),     QStringLiteral("Main.hs"),      QStringLiteral("script.R"),
        };
        for (const QString &file : files)
            QVERIFY2(SyntaxColours::definitionFor(file).isValid(), qPrintable(file));
        QVERIFY(!SyntaxColours::definitionFor(QStringLiteral("notes.txt")).isValid());
        QVERIFY(!SyntaxColours::definitionFor(QStringLiteral("picture.png")).isValid());
    }

    void coloursThePiecesOfALine()
    {
        const QStringList found = pieces(QStringLiteral("Player.cs"), QStringLiteral("return \"hi\"; // done"));
        QVERIFY2(found.contains(QStringLiteral("return=color.syntax.keyword")), qPrintable(found.join(u' ')));
        QVERIFY2(found.contains(QStringLiteral("\"hi\"=color.syntax.string")), qPrintable(found.join(u' ')));
        QVERIFY2(found.filter(QStringLiteral("=color.syntax.comment")).join(QString()).contains(QStringLiteral("done")),
                 qPrintable(found.join(u' ')));
        QVERIFY(pieces(QStringLiteral("tool.py"), QStringLiteral("x = 42")).contains(QStringLiteral("42=color.syntax.number")));
    }

    void carriesABlockCommentOnToTheNextLine()
    {
        SyntaxColours::LineColourer colourer(SyntaxColours::definitionFor(QStringLiteral("main.c")));
        KSyntaxHighlighting::State state;
        colourer.colour(QStringLiteral("/* starts here"), state);
        const QString next = QStringLiteral("int still_comment;");
        const QList<SyntaxColours::Span> spans = colourer.colour(next, state);
        QVERIFY(!spans.isEmpty());
        for (const SyntaxColours::Span &span : spans)
            QCOMPARE(SyntaxColours::tokenFor(span.format.textStyle()), QStringLiteral("color.syntax.comment"));

        KSyntaxHighlighting::State fresh;
        const QList<SyntaxColours::Span> alone = colourer.colour(next, fresh);
        QVERIFY(!alone.isEmpty());
        QCOMPARE(SyntaxColours::tokenFor(alone.first().format.textStyle()), QStringLiteral("color.syntax.type"));
    }

    void leavesPlainWordsAlone()
    {
        QCOMPARE(SyntaxColours::tokenFor(KSyntaxHighlighting::Theme::Normal), QString());
        QCOMPARE(SyntaxColours::tokenFor(KSyntaxHighlighting::Theme::Operator), QString());
    }
};

QTEST_MAIN(TestSyntaxColours)
#include "tst_syntaxcolours.moc"
