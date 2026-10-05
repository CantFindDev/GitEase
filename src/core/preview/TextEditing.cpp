#include "core/preview/TextEditing.h"

#include <QFileInfo>
#include <QHash>
#include <QStringDecoder>

namespace gitease::core::TextEditing {
namespace {

const QByteArray kBom("\xEF\xBB\xBF");

} // namespace

EditBlock check(qint64 size, const QByteArray &head, bool reservedByOther)
{
    if (size < 0)
        return EditBlock::Missing;
    if (reservedByOther)
        return EditBlock::ReservedByOther;
    if (size > kMaxBytes)
        return EditBlock::TooBig;
    if (head.contains('\0'))
        return EditBlock::NotText;
    qsizetype lineStart = 0;
    for (qsizetype end = head.indexOf('\n'); ; end = head.indexOf('\n', lineStart)) {
        const qsizetype lineEnd = end < 0 ? head.size() : end;
        if (lineEnd - lineStart > kMaxLineBytes)
            return EditBlock::LongLines;
        if (end < 0)
            break;
        lineStart = end + 1;
    }
    return EditBlock::None;
}

std::optional<TextFile> decode(const QByteArray &bytes)
{
    if (bytes.contains('\0'))
        return std::nullopt;
    TextFile file;
    QByteArrayView body(bytes);
    if (bytes.startsWith(kBom)) {
        file.bom = true;
        body = body.sliced(kBom.size());
    }
    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    QString text = decoder.decode(body);
    if (decoder.hasError())
        return std::nullopt;

    const qsizetype crlfCount = text.count(QStringLiteral("\r\n"));
    const qsizetype lfCount = text.count(QLatin1Char('\n'));
    file.crlf = crlfCount > 0 && crlfCount * 2 >= lfCount;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    file.finalNewline = text.endsWith(QLatin1Char('\n'));
    if (file.finalNewline)
        text.chop(1);
    file.text = std::move(text);
    return file;
}

QByteArray encode(const TextFile &file)
{
    QString text = file.text;
    if (file.finalNewline)
        text += QLatin1Char('\n');
    if (file.crlf)
        text.replace(QLatin1Char('\n'), QStringLiteral("\r\n"));
    QByteArray bytes = text.toUtf8();
    if (file.bom)
        bytes.prepend(kBom);
    return bytes;
}

Syntax syntaxFor(const QString &fileName)
{
    static const QHash<QString, Syntax> byEnding{
        {QStringLiteral("c"), Syntax::CLike},      {QStringLiteral("h"), Syntax::CLike},
        {QStringLiteral("cpp"), Syntax::CLike},    {QStringLiteral("hpp"), Syntax::CLike},
        {QStringLiteral("cc"), Syntax::CLike},     {QStringLiteral("cs"), Syntax::CLike},
        {QStringLiteral("java"), Syntax::CLike},   {QStringLiteral("js"), Syntax::CLike},
        {QStringLiteral("ts"), Syntax::CLike},     {QStringLiteral("jsx"), Syntax::CLike},
        {QStringLiteral("tsx"), Syntax::CLike},    {QStringLiteral("go"), Syntax::CLike},
        {QStringLiteral("rs"), Syntax::CLike},     {QStringLiteral("swift"), Syntax::CLike},
        {QStringLiteral("kt"), Syntax::CLike},     {QStringLiteral("gd"), Syntax::Python},
        {QStringLiteral("shader"), Syntax::CLike}, {QStringLiteral("hlsl"), Syntax::CLike},
        {QStringLiteral("glsl"), Syntax::CLike},   {QStringLiteral("css"), Syntax::CLike},
        {QStringLiteral("py"), Syntax::Python},    {QStringLiteral("sh"), Syntax::Shell},
        {QStringLiteral("bash"), Syntax::Shell},   {QStringLiteral("ps1"), Syntax::Shell},
        {QStringLiteral("json"), Syntax::Json},    {QStringLiteral("md"), Syntax::Markdown},
        {QStringLiteral("markdown"), Syntax::Markdown}, {QStringLiteral("ini"), Syntax::Ini},
        {QStringLiteral("cfg"), Syntax::Ini},      {QStringLiteral("toml"), Syntax::Ini},
        {QStringLiteral("yml"), Syntax::Yaml},     {QStringLiteral("yaml"), Syntax::Yaml},
        {QStringLiteral("xml"), Syntax::Xml},      {QStringLiteral("html"), Syntax::Xml},
        {QStringLiteral("svg"), Syntax::Xml},      {QStringLiteral("tscn"), Syntax::Ini},
        {QStringLiteral("lua"), Syntax::Lua},
    };
    const QString name = QFileInfo(fileName).fileName().toLower();
    if (name == QLatin1StringView(".gitignore") || name == QLatin1StringView(".gitattributes"))
        return Syntax::Shell;
    return byEnding.value(QFileInfo(name).suffix(), Syntax::Plain);
}

} // namespace gitease::core::TextEditing
