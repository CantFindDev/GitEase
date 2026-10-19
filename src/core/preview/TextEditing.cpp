#include "core/preview/TextEditing.h"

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

} // namespace gitease::core::TextEditing
