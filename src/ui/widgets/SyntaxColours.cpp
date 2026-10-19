#include "ui/widgets/SyntaxColours.h"

#include "ui/theme/Theme.h"

#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/Theme>

#include <QFileInfo>
#include <QHash>

#include <utility>

namespace gitease::ui::SyntaxColours {
namespace {

/// Every language definition, read once from the program's resources.
KSyntaxHighlighting::Repository &repository()
{
    static KSyntaxHighlighting::Repository repository;
    return repository;
}

/// Game engine files the definitions don't know by their ending, and the language they are written in.
const QHash<QString, QString> &engineFiles()
{
    static const QHash<QString, QString> byEnding{
        {QStringLiteral("shader"), QStringLiteral("GLSL")},   {QStringLiteral("hlsl"), QStringLiteral("GLSL")},
        {QStringLiteral("cginc"), QStringLiteral("GLSL")},    {QStringLiteral("compute"), QStringLiteral("GLSL")},
        {QStringLiteral("usf"), QStringLiteral("GLSL")},      {QStringLiteral("ush"), QStringLiteral("GLSL")},
        {QStringLiteral("tscn"), QStringLiteral("INI Files")}, {QStringLiteral("tres"), QStringLiteral("INI Files")},
        {QStringLiteral("godot"), QStringLiteral("INI Files")}, {QStringLiteral("uproject"), QStringLiteral("JSON")},
        {QStringLiteral("uplugin"), QStringLiteral("JSON")},  {QStringLiteral("asmdef"), QStringLiteral("JSON")},
        {QStringLiteral("unity"), QStringLiteral("YAML")},    {QStringLiteral("prefab"), QStringLiteral("YAML")},
        {QStringLiteral("meta"), QStringLiteral("YAML")},     {QStringLiteral("mat"), QStringLiteral("YAML")},
        {QStringLiteral("anim"), QStringLiteral("YAML")},     {QStringLiteral("controller"), QStringLiteral("YAML")},
        {QStringLiteral("asset"), QStringLiteral("YAML")},
    };
    return byEnding;
}

} // namespace

KSyntaxHighlighting::Definition definitionFor(const QString &fileName)
{
    const QString name = QFileInfo(fileName).fileName();
    KSyntaxHighlighting::Definition found = repository().definitionForFileName(name);
    if (found.isValid())
        return found;
    const QString language = engineFiles().value(QFileInfo(name).suffix().toLower());
    return language.isEmpty() ? found : repository().definitionForName(language);
}

QString tokenFor(KSyntaxHighlighting::Theme::TextStyle style)
{
    using Style = KSyntaxHighlighting::Theme::TextStyle;
    switch (style) {
    case Style::Keyword:
        return QStringLiteral("color.syntax.keyword");
    case Style::ControlFlow:
    case Style::Import:
    case Style::Preprocessor:
        return QStringLiteral("color.syntax.control");
    case Style::Function:
        return QStringLiteral("color.syntax.function");
    case Style::DataType:
    case Style::BuiltIn:
    case Style::Extension:
        return QStringLiteral("color.syntax.type");
    case Style::Variable:
    case Style::Attribute:
        return QStringLiteral("color.syntax.key");
    case Style::String:
    case Style::VerbatimString:
    case Style::SpecialString:
    case Style::Char:
    case Style::SpecialChar:
        return QStringLiteral("color.syntax.string");
    case Style::DecVal:
    case Style::BaseN:
    case Style::Float:
    case Style::Constant:
        return QStringLiteral("color.syntax.number");
    case Style::Comment:
    case Style::Documentation:
    case Style::Annotation:
    case Style::CommentVar:
    case Style::RegionMarker:
    case Style::Alert:
        return QStringLiteral("color.syntax.comment");
    case Style::Normal:
    case Style::Operator:
    case Style::Information:
    case Style::Warning:
    case Style::Others:
    case Style::Error:
        break;
    }
    return {};
}

QTextCharFormat formatFor(const KSyntaxHighlighting::Format &format)
{
    // Without a theme a format still says whether its language asks for bold or italic (headings, emphasis).
    static const KSyntaxHighlighting::Theme noTheme;
    QTextCharFormat look;
    const QString token = tokenFor(format.textStyle());
    if (!token.isEmpty())
        look.setForeground(themeColor(token));
    if (format.isBold(noTheme) || format.textStyle() == KSyntaxHighlighting::Theme::Alert)
        look.setFontWeight(QFont::Bold);
    if (format.isItalic(noTheme) || format.textStyle() == KSyntaxHighlighting::Theme::Comment)
        look.setFontItalic(true);
    return look;
}

LineColourer::LineColourer(const KSyntaxHighlighting::Definition &definition)
{
    setDefinition(definition);
}

QList<Span> LineColourer::colour(const QString &line, KSyntaxHighlighting::State &state)
{
    m_spans.clear();
    state = highlightLine(line, state);
    return std::exchange(m_spans, {});
}

void LineColourer::applyFormat(int offset, int length, const KSyntaxHighlighting::Format &format)
{
    static const KSyntaxHighlighting::Theme noTheme;
    const bool plain = tokenFor(format.textStyle()).isEmpty() && !format.isBold(noTheme) && !format.isItalic(noTheme);
    if (length > 0 && !plain)
        m_spans.append({offset, length, format});
}

} // namespace gitease::ui::SyntaxColours
