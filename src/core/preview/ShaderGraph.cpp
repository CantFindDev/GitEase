#include "core/preview/ShaderGraph.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cmath>

namespace gitease::core {
namespace {

/// "UnityEditor.ShaderGraph.MultiplyNode" without its namespace.
QString shortType(const QString &type)
{
    return type.section(QLatin1Char('.'), -1);
}

/// The id inside a reference, `{"m_Id": "…"}`.
QString refId(const QJsonValue &value)
{
    return value.toObject().value(QLatin1StringView("m_Id")).toString();
}

/// The ids of a list of references.
QStringList refIds(const QJsonValue &value)
{
    QStringList ids;
    for (const QJsonValue &entry : value.toArray()) {
        if (const QString id = refId(entry); !id.isEmpty())
            ids.append(id);
    }
    return ids;
}

/// Whether `value` is a reference to another object and nothing else.
bool isRef(const QJsonValue &value)
{
    const QJsonObject object = value.toObject();
    return value.isObject() && object.size() == 1 && object.contains(QLatin1StringView("m_Id"));
}

/// Whether `value` is a list of references.
bool isRefList(const QJsonValue &value)
{
    if (!value.isArray() || value.toArray().isEmpty())
        return false;
    const QJsonArray list = value.toArray();
    return std::all_of(list.begin(), list.end(), [](const QJsonValue &entry) { return isRef(entry); });
}

/// A number as short as it reads: "1", "0.5", "0.333".
QString numberText(double number)
{
    if (std::abs(number) < 0.0005)
        return QStringLiteral("0");
    if (number == std::floor(number) && std::abs(number) < 1e15)
        return QString::number(qint64(number));
    QString text = QString::number(number, 'f', 3);
    while (text.endsWith(QLatin1Char('0')))
        text.chop(1);
    if (text.endsWith(QLatin1Char('.')))
        text.chop(1);
    return text;
}

/// Any value as one line of text, for comparing and showing a setting.
QString textOf(const QJsonValue &value)
{
    switch (value.type()) {
    case QJsonValue::Bool:
        return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    case QJsonValue::Double:
        return numberText(value.toDouble());
    case QJsonValue::String:
        return value.toString();
    case QJsonValue::Array:
        return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
    case QJsonValue::Object:
        return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
    default:
        return {};
    }
}

/// Splits the text into its top-level JSON objects. Unity writes one per paragraph, but the
/// braces are counted rather than the blank lines, so line endings changed by a checkout and
/// blank lines inside a string do not matter.
QList<QByteArrayView> topLevelObjects(const QByteArray &text)
{
    QList<QByteArrayView> objects;
    int depth = 0;
    bool inString = false;
    qsizetype start = -1;
    for (qsizetype i = 0; i < text.size(); ++i) {
        const char c = text.at(i);
        if (inString) {
            if (c == '\\')
                ++i;
            else if (c == '"')
                inString = false;
            continue;
        }
        if (c == '"') {
            inString = true;
        } else if (c == '{') {
            if (depth++ == 0)
                start = i;
        } else if (c == '}') {
            if (depth == 0)
                return {}; // more closing than opening: not JSON
            if (--depth == 0)
                objects.append(QByteArrayView(text).sliced(start, i - start + 1));
        }
    }
    return depth == 0 ? objects : QList<QByteArrayView>();
}

/// The kind of value a port or property of Unity class `type` carries.
ShaderValueType valueTypeOf(const QString &type)
{
    struct Rule {
        const char *part;
        ShaderValueType kind;
    };
    // The first rule whose part the name holds; dynamic before vector, colour before vector.
    static const Rule rules[] = {
        {"DynamicMatrix", ShaderValueType::Matrix},  {"Dynamic", ShaderValueType::Dynamic},
        {"Vector1", ShaderValueType::Float},         {"Float", ShaderValueType::Float},
        {"Vector2", ShaderValueType::Vector2},       {"UVMaterialSlot", ShaderValueType::Vector2},
        {"Vector3", ShaderValueType::Vector3},       {"ColorRGBMaterialSlot", ShaderValueType::Vector3},
        {"Position", ShaderValueType::Vector3},      {"Normal", ShaderValueType::Vector3},
        {"Tangent", ShaderValueType::Vector3},       {"ViewDirection", ShaderValueType::Vector3},
        {"Vector4", ShaderValueType::Vector4},       {"Color", ShaderValueType::Vector4},
        {"ScreenPosition", ShaderValueType::Vector4}, {"VertexColor", ShaderValueType::Vector4},
        {"Boolean", ShaderValueType::Boolean},       {"Matrix", ShaderValueType::Matrix},
        {"Texture", ShaderValueType::Texture},       {"Cubemap", ShaderValueType::Texture},
        {"VirtualTexture", ShaderValueType::Texture}, {"SamplerState", ShaderValueType::Sampler},
        {"Gradient", ShaderValueType::Gradient},
    };
    for (const Rule &rule : rules) {
        if (type.contains(QLatin1StringView(rule.part)))
            return rule.kind;
    }
    return ShaderValueType::Other;
}

/// How many numbers a value of `type` shows; 0 for any.
int widthOf(ShaderValueType type)
{
    switch (type) {
    case ShaderValueType::Float:
    case ShaderValueType::Boolean:
        return 1;
    case ShaderValueType::Vector2:
        return 2;
    case ShaderValueType::Vector3:
        return 3;
    case ShaderValueType::Vector4:
        return 4;
    default:
        return 0;
    }
}

/// The numbers of a value: a number, a true/false, or {x, y, z, w} / {r, g, b, a}; nothing for a
/// matrix or a gradient. `isColor` is set for {r, g, b, a}.
QList<double> numbersOf(const QJsonValue &value, bool *isColor)
{
    if (value.isDouble())
        return {value.toDouble()};
    if (value.isBool())
        return {value.toBool() ? 1.0 : 0.0};
    const QJsonObject object = value.toObject();
    QList<double> numbers;
    for (const char *names : {"xyzw", "rgba"}) {
        for (const char *name = names; *name; ++name) {
            const QJsonValue part = object.value(QLatin1StringView(name, 1));
            if (!part.isDouble())
                break;
            numbers.append(part.toDouble());
        }
        if (!numbers.isEmpty()) {
            if (isColor && names[0] == 'r')
                *isColor = true;
            return numbers;
        }
    }
    return numbers;
}

/// The texture guid inside a texture value: {"m_SerializedTexture": "{\"texture\":{…guid…}}", "m_Guid": …}.
QString textureGuidOf(const QJsonValue &value)
{
    const QJsonObject object = value.toObject();
    const QJsonObject serialized = QJsonDocument::fromJson(object.value(QLatin1StringView("m_SerializedTexture")).toString().toUtf8()).object();
    const QString guid = serialized.value(QLatin1StringView("texture")).toObject().value(QLatin1StringView("guid")).toString();
    return guid.isEmpty() ? object.value(QLatin1StringView("m_Guid")).toString() : guid;
}

/// Fields every node has, shown elsewhere or not worth showing as a setting.
bool isCommonNodeField(const QString &key)
{
    static const QSet<QString> common{
        QStringLiteral("m_SGVersion"),        QStringLiteral("m_Type"),          QStringLiteral("m_ObjectId"),
        QStringLiteral("m_Group"),            QStringLiteral("m_Name"),          QStringLiteral("m_DrawState"),
        QStringLiteral("m_Slots"),            QStringLiteral("synonyms"),        QStringLiteral("m_PreviewExpanded"),
        QStringLiteral("m_PreviewMode"),      QStringLiteral("m_CustomColors"),  QStringLiteral("m_SerializedSubGraph"),
        QStringLiteral("m_SerializedDescriptor"), QStringLiteral("m_Property"),  QStringLiteral("m_Keyword"),
        QStringLiteral("m_Dropdown"),         QStringLiteral("m_DismissedVersion"), QStringLiteral("m_PropertyGuids"),
        QStringLiteral("m_PropertyIds"),      QStringLiteral("m_ActiveSubTarget"),
        // Shader Graph before 10
        QStringLiteral("m_GuidSerialized"),   QStringLiteral("m_GroupGuidSerialized"), QStringLiteral("m_NodeVersion"),
        QStringLiteral("m_SerializableSlots"), QStringLiteral("m_PropertyGuidSerialized"),
        QStringLiteral("m_KeywordGuidSerialized"), QStringLiteral("m_SerializableSubShaders"),
    };
    return common.contains(key);
}

/// The objects of the file by their id.
using Objects = QHash<QString, QJsonObject>;

/// Every setting of `object` by its field name, sorted, following references into the objects
/// they name (an HDRP target keeps its settings in such objects), at most `depth` deep.
void addSettings(const QJsonObject &object, const Objects &objects, int depth, QList<std::pair<QString, QString>> &settings)
{
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (isCommonNodeField(it.key()))
            continue;
        if (isRef(it.value()) || isRefList(it.value())) {
            if (depth <= 0)
                continue;
            const QStringList ids = isRef(it.value()) ? QStringList{refId(it.value())} : refIds(it.value());
            for (const QString &id : ids) {
                if (objects.contains(id))
                    addSettings(objects.value(id), objects, depth - 1, settings);
            }
            continue;
        }
        settings.emplaceBack(it.key(), textOf(it.value()));
    }
}

/// Sorts settings by name, so two versions compare in the same order.
void sortSettings(QList<std::pair<QString, QString>> &settings)
{
    std::stable_sort(settings.begin(), settings.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
}

/// One port from its slot object.
ShaderGraphPort portOf(const QJsonObject &slot)
{
    static const QHash<QString, QString> bindings{
        {QStringLiteral("PositionMaterialSlot"), QStringLiteral("position")},
        {QStringLiteral("NormalMaterialSlot"), QStringLiteral("normal")},
        {QStringLiteral("TangentMaterialSlot"), QStringLiteral("tangent")},
        {QStringLiteral("BitangentMaterialSlot"), QStringLiteral("bitangent")},
        {QStringLiteral("ViewDirectionMaterialSlot"), QStringLiteral("viewDirection")},
        {QStringLiteral("UVMaterialSlot"), QStringLiteral("uv")},
        {QStringLiteral("ScreenPositionMaterialSlot"), QStringLiteral("screenPosition")},
        {QStringLiteral("VertexColorMaterialSlot"), QStringLiteral("vertexColor")},
    };
    const QString type = shortType(slot.value(QLatin1StringView("m_Type")).toString());
    ShaderGraphPort port;
    port.id = slot.value(QLatin1StringView("m_Id")).toInt();
    port.name = slot.value(QLatin1StringView("m_DisplayName")).toString();
    port.output = slot.value(QLatin1StringView("m_SlotType")).toInt() == 1;
    port.hidden = slot.value(QLatin1StringView("m_Hidden")).toBool();
    port.type = valueTypeOf(type);
    if (port.output)
        return port;
    port.binding = bindings.value(type);
    if (!port.binding.isEmpty()) {
        for (const char *field : {"m_Space", "m_Channel", "m_ScreenSpaceType"}) {
            if (const QJsonValue space = slot.value(QLatin1StringView(field)); space.isDouble())
                port.bindingSpace = space.toInt();
        }
        return port; // a binding has no value of its own to show
    }
    if (port.type == ShaderValueType::Texture) {
        port.textureGuid = textureGuidOf(slot.value(QLatin1StringView("m_Texture")));
        return port;
    }
    port.value = numbersOf(slot.value(QLatin1StringView("m_Value")), &port.isColor);
    port.isColor = port.isColor || type.startsWith(QLatin1StringView("ColorRGB"));
    if (const int width = widthOf(port.type); width > 0 && port.value.size() > width)
        port.value.resize(width);
    return port;
}

/// One input from its property, keyword or dropdown object.
ShaderGraphInput inputOf(const QJsonObject &object, const QString &kind)
{
    ShaderGraphInput input;
    input.id = object.value(QLatin1StringView("m_ObjectId")).toString();
    input.kind = kind;
    input.name = object.value(QLatin1StringView("m_Name")).toString();
    input.reference = object.value(QLatin1StringView("m_OverrideReferenceName")).toString();
    if (input.reference.isEmpty())
        input.reference = object.value(QLatin1StringView("m_DefaultReferenceName")).toString();
    const QString type = shortType(object.value(QLatin1StringView("m_Type")).toString());
    const QJsonValue value = object.value(QLatin1StringView("m_Value"));
    if (kind == QLatin1StringView("keyword"))
        input.type = object.value(QLatin1StringView("m_KeywordType")).toInt() == 0 ? ShaderValueType::Boolean : ShaderValueType::Other;
    else
        input.type = valueTypeOf(type);
    if (input.type == ShaderValueType::Texture) {
        input.textureGuid = textureGuidOf(value);
        input.value = input.textureGuid;
        return input;
    }
    input.numbers = numbersOf(value, &input.isColor);
    if (const int width = widthOf(input.type); width > 0 && input.numbers.size() > width)
        input.numbers.resize(width);
    input.value = input.numbers.isEmpty() ? textOf(value) : ShaderGraphs::numbersText(input.numbers);
    return input;
}

/// What a port shows as its value, for comparing two versions of it.
QString portText(const ShaderGraphPort &port)
{
    if (!port.binding.isEmpty())
        return port.binding + QLatin1Char(' ') + QString::number(port.bindingSpace);
    if (!port.textureGuid.isEmpty())
        return port.textureGuid;
    return ShaderGraphs::numbersText(port.value);
}

/// The settings that differ between `before` and `now`, as field changes.
void compareSettings(const QList<std::pair<QString, QString>> &before, const QList<std::pair<QString, QString>> &now,
                     QList<ShaderGraphFieldChange> &fields)
{
    QHash<QString, QString> was;
    for (const auto &[name, value] : before)
        was.insert(name, value);
    QSet<QString> seen;
    for (const auto &[name, value] : now) {
        seen.insert(name);
        if (!was.contains(name) || was.value(name) != value)
            fields.append({ShaderGraphFieldChange::What::Setting, name, was.value(name), value});
    }
    for (const auto &[name, value] : before) {
        if (!seen.contains(name))
            fields.append({ShaderGraphFieldChange::What::Setting, name, value, QString()});
    }
}

/// Whether two places are further apart than a rounding error.
bool movedApart(const QPointF &a, const QPointF &b)
{
    return std::abs(a.x() - b.x()) > 0.5 || std::abs(a.y() - b.y()) > 0.5;
}

/// The index of every node by its id.
void indexNodes(ShaderGraph &graph)
{
    graph.nodeIndex.clear();
    for (qsizetype i = 0; i < graph.nodes.size(); ++i)
        graph.nodeIndex.insert(graph.nodes.at(i).id, i);
}

/// The ports `node` draws: not hidden, and when collapsed only those with a wire.
QList<int> shownPortsOf(const ShaderGraphNode &node, const QSet<std::pair<QString, int>> &wired)
{
    QList<int> inputs;
    QList<int> outputs;
    for (const ShaderGraphPort &port : node.ports) {
        if (port.hidden || (!node.expanded && !wired.contains({node.id, port.id})))
            continue;
        (port.output ? outputs : inputs).append(port.id);
    }
    return inputs + outputs;
}

/// A rectangle written as {x, y, width, height}.
QRectF rectOf(const QJsonValue &value)
{
    const QJsonObject rect = value.toObject();
    return QRectF(rect.value(QLatin1StringView("x")).toDouble(), rect.value(QLatin1StringView("y")).toDouble(),
                  rect.value(QLatin1StringView("width")).toDouble(), rect.value(QLatin1StringView("height")).toDouble());
}

/// A guid Shader Graph before 10 wrote, empty for its all-zero "none".
QString legacyGuid(const QJsonValue &value)
{
    const QString guid = value.isObject() ? value.toObject().value(QLatin1StringView("m_GuidSerialized")).toString() : value.toString();
    return std::all_of(guid.cbegin(), guid.cend(), [](QChar c) { return c == QLatin1Char('0') || c == QLatin1Char('-'); }) ? QString() : guid;
}

/// One entry Shader Graph before 10 wrote as {"typeInfo": {"fullName": …}, "JSONnodeData": "<json>"}:
/// the object inside the string, with its class name put in as `m_Type` like Shader Graph 10 writes it.
QJsonObject unwrapLegacy(const QJsonValue &entry)
{
    const QJsonObject wrapper = entry.toObject();
    const QJsonValue data = wrapper.value(QLatin1StringView("JSONnodeData"));
    QJsonObject object = data.isObject() ? data.toObject() : QJsonDocument::fromJson(data.toString().toUtf8()).object();
    if (!object.isEmpty())
        object.insert(QStringLiteral("m_Type"), wrapper.value(QLatin1StringView("typeInfo")).toObject().value(QLatin1StringView("fullName")));
    return object;
}

/// A graph written by Shader Graph before 10 (Unity 2020.1 and older): one object with every node,
/// slot, edge and property in a string of its own. Its master node is an ordinary node on the
/// canvas, so there is no stack.
ShaderGraph parseLegacy(const QJsonObject &root)
{
    ShaderGraph graph;
    graph.legacy = true;
    if (!root.value(QLatin1StringView("m_SerializableNodes")).isArray())
        return graph;
    graph.ok = true;
    graph.path = root.value(QLatin1StringView("m_Path")).toString();
    graph.masterNode = legacyGuid(root.value(QLatin1StringView("m_ActiveOutputNodeGuidSerialized")));

    const auto readInputs = [&](const char *field, const QString &kind) {
        for (const QJsonValue &entry : root.value(QLatin1StringView(field)).toArray()) {
            QJsonObject object = unwrapLegacy(entry);
            if (object.isEmpty())
                continue;
            object.insert(QStringLiteral("m_ObjectId"), legacyGuid(object.value(QLatin1StringView("m_Guid"))));
            graph.inputs.append(inputOf(object, kind));
        }
    };
    readInputs("m_SerializedProperties", QStringLiteral("property"));
    readInputs("m_SerializedKeywords", QStringLiteral("keyword"));

    for (const QJsonValue &entry : root.value(QLatin1StringView("m_SerializableNodes")).toArray()) {
        const QJsonObject object = unwrapLegacy(entry);
        const QString id = object.value(QLatin1StringView("m_GuidSerialized")).toString();
        if (id.isEmpty() || graph.nodeIndex.contains(id))
            continue;
        ShaderGraphNode node;
        node.id = id;
        node.type = shortType(object.value(QLatin1StringView("m_Type")).toString());
        node.title = object.value(QLatin1StringView("m_Name")).toString();
        node.group = legacyGuid(object.value(QLatin1StringView("m_GroupGuidSerialized")));
        const QJsonObject drawState = object.value(QLatin1StringView("m_DrawState")).toObject();
        node.expanded = drawState.value(QLatin1StringView("m_Expanded")).toBool(true);
        node.rect = rectOf(drawState.value(QLatin1StringView("m_Position")));
        for (const QJsonValue &slot : object.value(QLatin1StringView("m_SerializableSlots")).toArray()) {
            if (const QJsonObject port = unwrapLegacy(slot); !port.isEmpty())
                node.ports.append(portOf(port));
        }
        for (const char *field : {"m_PropertyGuidSerialized", "m_KeywordGuidSerialized"}) {
            if (const QString input = legacyGuid(object.value(QLatin1StringView(field))); !input.isEmpty())
                node.input = input;
        }
        const QJsonObject subGraph = QJsonDocument::fromJson(object.value(QLatin1StringView("m_SerializedSubGraph")).toString().toUtf8()).object();
        node.subGraphGuid = subGraph.value(QLatin1StringView("subGraph")).toObject().value(QLatin1StringView("guid")).toString();
        addSettings(object, {}, 0, node.settings);
        sortSettings(node.settings);
        if (node.type == QLatin1StringView("PropertyNode")) {
            if (const ShaderGraphInput *input = graph.input(node.input))
                node.title = input->name;
        }
        graph.subGraph = graph.subGraph || node.type == QLatin1StringView("SubGraphOutputNode");
        graph.nodeIndex.insert(id, graph.nodes.size());
        graph.nodes.append(std::move(node));
    }

    for (const QJsonValue &entry : root.value(QLatin1StringView("m_SerializableEdges")).toArray()) {
        const QJsonObject edge = unwrapLegacy(entry);
        const QJsonObject from = edge.value(QLatin1StringView("m_OutputSlot")).toObject();
        const QJsonObject to = edge.value(QLatin1StringView("m_InputSlot")).toObject();
        ShaderGraphEdge wire{from.value(QLatin1StringView("m_NodeGUIDSerialized")).toString(), from.value(QLatin1StringView("m_SlotId")).toInt(),
                             to.value(QLatin1StringView("m_NodeGUIDSerialized")).toString(), to.value(QLatin1StringView("m_SlotId")).toInt()};
        if (graph.nodeIndex.contains(wire.fromNode) && graph.nodeIndex.contains(wire.toNode))
            graph.edges.append(wire);
    }

    for (const QJsonValue &entry : root.value(QLatin1StringView("m_Groups")).toArray()) {
        const QJsonObject object = entry.toObject();
        const QJsonObject position = object.value(QLatin1StringView("m_Position")).toObject();
        graph.groups.append({legacyGuid(object.value(QLatin1StringView("m_GuidSerialized"))), object.value(QLatin1StringView("m_Title")).toString(),
                             QPointF(position.value(QLatin1StringView("x")).toDouble(), position.value(QLatin1StringView("y")).toDouble())});
    }
    for (const QJsonValue &entry : root.value(QLatin1StringView("m_StickyNotes")).toArray()) {
        const QJsonObject object = entry.toObject();
        graph.notes.append({legacyGuid(object.value(QLatin1StringView("m_GuidSerialized"))), object.value(QLatin1StringView("m_Title")).toString(),
                            object.value(QLatin1StringView("m_Content")).toString(), rectOf(object.value(QLatin1StringView("m_Position"))),
                            legacyGuid(object.value(QLatin1StringView("m_GroupGuidSerialized")))});
    }
    return graph;
}

} // namespace

const ShaderGraphPort *ShaderGraphNode::port(int portId) const
{
    for (const ShaderGraphPort &candidate : ports) {
        if (candidate.id == portId)
            return &candidate;
    }
    return nullptr;
}

QString ShaderGraphEdge::key() const
{
    return fromNode + QLatin1Char(':') + QString::number(fromPort) + QLatin1Char('>') + toNode + QLatin1Char(':')
        + QString::number(toPort);
}

const ShaderGraphNode *ShaderGraph::node(const QString &nodeId) const
{
    const auto it = nodeIndex.constFind(nodeId);
    return it == nodeIndex.cend() ? nullptr : &nodes.at(*it);
}

const ShaderGraphInput *ShaderGraph::input(const QString &inputId) const
{
    for (const ShaderGraphInput &candidate : inputs) {
        if (candidate.id == inputId)
            return &candidate;
    }
    return nullptr;
}

bool ShaderGraphChanges::isEmpty() const
{
    return nodes.isEmpty() && inputs.isEmpty() && notes.isEmpty() && targets.isEmpty() && groupsRetitled.isEmpty()
        && edgesAdded.isEmpty() && edgesRemoved.isEmpty();
}

bool ShaderGraphs::isShaderGraphPath(const QString &path)
{
    return path.endsWith(QLatin1StringView(".shadergraph"), Qt::CaseInsensitive)
        || path.endsWith(QLatin1StringView(".shadersubgraph"), Qt::CaseInsensitive);
}

ShaderGraph ShaderGraphs::parse(const QByteArray &text)
{
    ShaderGraph graph;
    const QList<QByteArrayView> parts = topLevelObjects(text);
    if (parts.isEmpty())
        return graph;

    QJsonObject root;
    Objects objects;
    for (qsizetype i = 0; i < parts.size(); ++i) {
        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(parts.at(i).toByteArray(), &error);
        if (error.error != QJsonParseError::NoError || !document.isObject())
            return graph;
        const QJsonObject object = document.object();
        if (i == 0)
            root = object;
        else
            objects.insert(object.value(QLatin1StringView("m_ObjectId")).toString(), object);
    }
    if (root.contains(QLatin1StringView("m_SerializableNodes")))
        return parts.size() == 1 ? parseLegacy(root) : graph;
    if (!root.value(QLatin1StringView("m_Type")).toString().endsWith(QLatin1StringView("GraphData"))
        || !root.value(QLatin1StringView("m_Nodes")).isArray())
        return graph;

    graph.ok = true;
    graph.path = root.value(QLatin1StringView("m_Path")).toString();
    graph.subGraph = !refId(root.value(QLatin1StringView("m_OutputNode"))).isEmpty();

    const auto readInputs = [&](const char *field, const QString &kind) {
        for (const QString &id : refIds(root.value(QLatin1StringView(field)))) {
            if (objects.contains(id))
                graph.inputs.append(inputOf(objects.value(id), kind));
        }
    };
    readInputs("m_Properties", QStringLiteral("property"));
    readInputs("m_Keywords", QStringLiteral("keyword"));
    readInputs("m_Dropdowns", QStringLiteral("dropdown"));

    const auto readStack = [&](const char *field, ShaderGraphStack &stack) {
        const QJsonObject context = root.value(QLatin1StringView(field)).toObject();
        const QJsonObject position = context.value(QLatin1StringView("m_Position")).toObject();
        stack.position = {position.value(QLatin1StringView("x")).toDouble(), position.value(QLatin1StringView("y")).toDouble()};
        stack.blocks = refIds(context.value(QLatin1StringView("m_Blocks")));
    };
    readStack("m_VertexContext", graph.vertex);
    readStack("m_FragmentContext", graph.fragment);
    QHash<QString, QString> contextOf;
    for (const QString &id : graph.vertex.blocks)
        contextOf.insert(id, QStringLiteral("vertex"));
    for (const QString &id : graph.fragment.blocks)
        contextOf.insert(id, QStringLiteral("fragment"));

    for (const QString &id : refIds(root.value(QLatin1StringView("m_Nodes")))) {
        if (!objects.contains(id))
            continue;
        const QJsonObject object = objects.value(id);
        ShaderGraphNode node;
        node.id = id;
        node.type = shortType(object.value(QLatin1StringView("m_Type")).toString());
        node.title = object.value(QLatin1StringView("m_Name")).toString();
        node.group = refId(object.value(QLatin1StringView("m_Group")));
        node.context = contextOf.value(id);
        node.descriptor = object.value(QLatin1StringView("m_SerializedDescriptor")).toString();
        const QJsonObject drawState = object.value(QLatin1StringView("m_DrawState")).toObject();
        node.expanded = drawState.value(QLatin1StringView("m_Expanded")).toBool(true);
        const QJsonObject rect = drawState.value(QLatin1StringView("m_Position")).toObject();
        node.rect = QRectF(rect.value(QLatin1StringView("x")).toDouble(), rect.value(QLatin1StringView("y")).toDouble(),
                           rect.value(QLatin1StringView("width")).toDouble(), rect.value(QLatin1StringView("height")).toDouble());
        for (const QString &slotId : refIds(object.value(QLatin1StringView("m_Slots")))) {
            if (objects.contains(slotId))
                node.ports.append(portOf(objects.value(slotId)));
        }
        for (const char *field : {"m_Property", "m_Keyword", "m_Dropdown"}) {
            if (const QString input = refId(object.value(QLatin1StringView(field))); !input.isEmpty())
                node.input = input;
        }
        const QJsonObject subGraph = QJsonDocument::fromJson(object.value(QLatin1StringView("m_SerializedSubGraph")).toString().toUtf8()).object();
        node.subGraphGuid = subGraph.value(QLatin1StringView("subGraph")).toObject().value(QLatin1StringView("guid")).toString();
        addSettings(object, objects, 0, node.settings);
        sortSettings(node.settings);
        if (node.type == QLatin1StringView("PropertyNode")) {
            if (const ShaderGraphInput *input = graph.input(node.input))
                node.title = input->name;
        } else if (!node.context.isEmpty()) {
            const auto visible = std::find_if(node.ports.cbegin(), node.ports.cend(), [](const ShaderGraphPort &port) { return !port.hidden; });
            node.title = visible != node.ports.cend() && !visible->name.isEmpty()
                ? visible->name
                : wordsOf(object.value(QLatin1StringView("m_SerializedDescriptor")).toString());
        }
        graph.nodes.append(std::move(node));
    }
    indexNodes(graph);

    for (const QJsonValue &entry : root.value(QLatin1StringView("m_Edges")).toArray()) {
        const QJsonObject edge = entry.toObject();
        const QJsonObject from = edge.value(QLatin1StringView("m_OutputSlot")).toObject();
        const QJsonObject to = edge.value(QLatin1StringView("m_InputSlot")).toObject();
        ShaderGraphEdge wire{refId(from.value(QLatin1StringView("m_Node"))), from.value(QLatin1StringView("m_SlotId")).toInt(),
                             refId(to.value(QLatin1StringView("m_Node"))), to.value(QLatin1StringView("m_SlotId")).toInt()};
        if (graph.nodeIndex.contains(wire.fromNode) && graph.nodeIndex.contains(wire.toNode))
            graph.edges.append(wire);
    }

    for (const QString &id : refIds(root.value(QLatin1StringView("m_GroupDatas")))) {
        const QJsonObject object = objects.value(id);
        const QJsonObject position = object.value(QLatin1StringView("m_Position")).toObject();
        graph.groups.append({id, object.value(QLatin1StringView("m_Title")).toString(),
                             QPointF(position.value(QLatin1StringView("x")).toDouble(), position.value(QLatin1StringView("y")).toDouble())});
    }
    for (const QString &id : refIds(root.value(QLatin1StringView("m_StickyNoteDatas")))) {
        const QJsonObject object = objects.value(id);
        const QJsonObject rect = object.value(QLatin1StringView("m_Position")).toObject();
        graph.notes.append({id, object.value(QLatin1StringView("m_Title")).toString(), object.value(QLatin1StringView("m_Content")).toString(),
                            QRectF(rect.value(QLatin1StringView("x")).toDouble(), rect.value(QLatin1StringView("y")).toDouble(),
                                   rect.value(QLatin1StringView("width")).toDouble(), rect.value(QLatin1StringView("height")).toDouble()),
                            refId(object.value(QLatin1StringView("m_Group")))});
    }
    for (const QString &id : refIds(root.value(QLatin1StringView("m_ActiveTargets")))) {
        const QJsonObject object = objects.value(id);
        ShaderGraphTarget target;
        target.id = id;
        target.type = shortType(object.value(QLatin1StringView("m_Type")).toString());
        const QString sub = refId(object.value(QLatin1StringView("m_ActiveSubTarget")));
        if (objects.contains(sub)) {
            target.subTarget = shortType(objects.value(sub).value(QLatin1StringView("m_Type")).toString());
            addSettings(objects.value(sub), objects, 2, target.settings);
        }
        addSettings(object, objects, 2, target.settings);
        sortSettings(target.settings);
        graph.targets.append(std::move(target));
    }
    return graph;
}

ShaderGraphChanges ShaderGraphs::compare(const ShaderGraph &before, const ShaderGraph &now)
{
    using What = ShaderGraphFieldChange::What;
    ShaderGraphChanges changes;
    const auto stackPlace = [](const ShaderGraph &graph, const QString &id) {
        const qsizetype vertex = graph.vertex.blocks.indexOf(id);
        return vertex >= 0 ? vertex : graph.fragment.blocks.indexOf(id);
    };

    for (const ShaderGraphNode &node : now.nodes) {
        const ShaderGraphNode *was = before.node(node.id);
        if (!was) {
            changes.nodes.insert(node.id, {ShaderGraphChange::Added, false, {}});
            ++changes.nodesAdded;
            continue;
        }
        ShaderGraphItemChange item;
        if (was->title != node.title)
            item.fields.append({What::Title, QString(), was->title, node.title});
        for (const ShaderGraphPort &port : node.ports) {
            const ShaderGraphPort *old = was->port(port.id);
            if (!old) {
                if (!port.hidden)
                    item.fields.append({What::PortAdded, port.name, QString(), portText(port)});
            } else if (portText(*old) != portText(port)) {
                item.fields.append({What::Port, port.name, portText(*old), portText(port)});
            } else if (old->name != port.name) {
                item.fields.append({What::Name, port.name, old->name, port.name});
            }
        }
        for (const ShaderGraphPort &port : was->ports) {
            if (!node.port(port.id) && !port.hidden)
                item.fields.append({What::PortRemoved, port.name, portText(port), QString()});
        }
        compareSettings(was->settings, node.settings, item.fields);
        item.moved = node.context.isEmpty() ? movedApart(was->rect.topLeft(), node.rect.topLeft()) || was->expanded != node.expanded
                                                  || was->group != node.group
                                            : was->context != node.context || stackPlace(before, node.id) != stackPlace(now, node.id);
        if (!item.fields.isEmpty()) {
            item.change = ShaderGraphChange::Changed;
            ++changes.nodesChanged;
        } else if (item.moved) {
            item.change = ShaderGraphChange::Moved;
            ++changes.nodesMoved;
        } else {
            continue;
        }
        changes.nodes.insert(node.id, item);
    }
    for (const ShaderGraphNode &node : before.nodes) {
        if (!now.node(node.id)) {
            changes.nodes.insert(node.id, {ShaderGraphChange::Removed, false, {}});
            ++changes.nodesRemoved;
        }
    }

    QSet<QString> edgesBefore;
    for (const ShaderGraphEdge &edge : before.edges)
        edgesBefore.insert(edge.key());
    QSet<QString> edgesNow;
    for (const ShaderGraphEdge &edge : now.edges)
        edgesNow.insert(edge.key());
    changes.edgesAdded = edgesNow - edgesBefore;
    changes.edgesRemoved = edgesBefore - edgesNow;

    for (const ShaderGraphInput &input : now.inputs) {
        const ShaderGraphInput *was = before.input(input.id);
        if (!was) {
            changes.inputs.insert(input.id, {ShaderGraphChange::Added, false, {}});
            continue;
        }
        ShaderGraphItemChange item{ShaderGraphChange::Changed, false, {}};
        if (was->name != input.name)
            item.fields.append({What::Name, input.name, was->name, input.name});
        if (was->value != input.value)
            item.fields.append({What::Value, input.name, was->value, input.value});
        if (was->reference != input.reference)
            item.fields.append({What::Reference, input.name, was->reference, input.reference});
        if (!item.fields.isEmpty())
            changes.inputs.insert(input.id, item);
    }
    for (const ShaderGraphInput &input : before.inputs) {
        if (!now.input(input.id))
            changes.inputs.insert(input.id, {ShaderGraphChange::Removed, false, {}});
    }

    QHash<QString, const ShaderGraphNote *> notesBefore;
    for (const ShaderGraphNote &note : before.notes)
        notesBefore.insert(note.id, &note);
    QSet<QString> notesNow;
    for (const ShaderGraphNote &note : now.notes) {
        notesNow.insert(note.id);
        const ShaderGraphNote *was = notesBefore.value(note.id);
        if (!was) {
            changes.notes.insert(note.id, {ShaderGraphChange::Added, false, {}});
            continue;
        }
        ShaderGraphItemChange item{ShaderGraphChange::Changed, movedApart(was->rect.topLeft(), note.rect.topLeft()), {}};
        if (was->title != note.title)
            item.fields.append({What::Title, QString(), was->title, note.title});
        if (was->content != note.content)
            item.fields.append({What::Value, QString(), was->content, note.content});
        if (item.fields.isEmpty() && !item.moved)
            continue;
        if (item.fields.isEmpty())
            item.change = ShaderGraphChange::Moved;
        changes.notes.insert(note.id, item);
    }
    for (const ShaderGraphNote &note : before.notes) {
        if (!notesNow.contains(note.id))
            changes.notes.insert(note.id, {ShaderGraphChange::Removed, false, {}});
    }

    QHash<QString, QString> groupTitles;
    for (const ShaderGraphGroup &group : before.groups)
        groupTitles.insert(group.id, group.title);
    for (const ShaderGraphGroup &group : now.groups) {
        if (groupTitles.contains(group.id) && groupTitles.value(group.id) != group.title)
            changes.groupsRetitled.insert(group.id);
    }

    QHash<QString, const ShaderGraphTarget *> targetsBefore;
    for (const ShaderGraphTarget &target : before.targets)
        targetsBefore.insert(target.id, &target);
    QSet<QString> targetsNow;
    for (const ShaderGraphTarget &target : now.targets) {
        targetsNow.insert(target.id);
        const ShaderGraphTarget *was = targetsBefore.value(target.id);
        if (!was) {
            changes.targets.insert(target.id, {ShaderGraphChange::Added, false, {}});
            continue;
        }
        ShaderGraphItemChange item{ShaderGraphChange::Changed, false, {}};
        if (was->subTarget != target.subTarget)
            item.fields.append({What::Title, QString(), was->subTarget, target.subTarget});
        compareSettings(was->settings, target.settings, item.fields);
        if (!item.fields.isEmpty())
            changes.targets.insert(target.id, item);
    }
    for (const ShaderGraphTarget &target : before.targets) {
        if (!targetsNow.contains(target.id))
            changes.targets.insert(target.id, {ShaderGraphChange::Removed, false, {}});
    }
    return changes;
}

ShaderGraph ShaderGraphs::combined(const ShaderGraph &before, const ShaderGraph &now)
{
    ShaderGraph graph = now;
    if (!now.ok)
        return before;
    QSet<QString> groupIds;
    for (const ShaderGraphGroup &group : graph.groups)
        groupIds.insert(group.id);
    QSet<QString> neededGroups;
    for (const ShaderGraphNode &node : before.nodes) {
        if (graph.nodeIndex.contains(node.id))
            continue;
        graph.nodes.append(node);
        neededGroups.insert(node.group);
        // A removed block goes back into its stack where it was, as near as the stack now allows.
        ShaderGraphStack *stack = node.context == QLatin1StringView("vertex") ? &graph.vertex
                                : node.context == QLatin1StringView("fragment") ? &graph.fragment
                                                                               : nullptr;
        if (stack) {
            const ShaderGraphStack &was = node.context == QLatin1StringView("vertex") ? before.vertex : before.fragment;
            const qsizetype at = std::min(was.blocks.indexOf(node.id), stack->blocks.size());
            stack->blocks.insert(std::max<qsizetype>(at, 0), node.id);
        }
    }
    indexNodes(graph);

    QSet<QString> edges;
    for (const ShaderGraphEdge &edge : graph.edges)
        edges.insert(edge.key());
    for (const ShaderGraphEdge &edge : before.edges) {
        if (!edges.contains(edge.key()) && graph.nodeIndex.contains(edge.fromNode) && graph.nodeIndex.contains(edge.toNode))
            graph.edges.append(edge);
    }
    QSet<QString> notes;
    for (const ShaderGraphNote &note : graph.notes)
        notes.insert(note.id);
    for (const ShaderGraphNote &note : before.notes) {
        if (!notes.contains(note.id)) {
            graph.notes.append(note);
            neededGroups.insert(note.group);
        }
    }
    for (const ShaderGraphGroup &group : before.groups) {
        if (!groupIds.contains(group.id) && neededGroups.contains(group.id))
            graph.groups.append(group);
    }
    for (const ShaderGraphInput &input : before.inputs) {
        if (!graph.input(input.id))
            graph.inputs.append(input);
    }
    return graph;
}

ShaderGraphLayout ShaderGraphs::layOut(const ShaderGraph &graph, const ShaderGraphMetrics &metrics,
                                       const std::function<qreal(const QString &)> &textWidth)
{
    ShaderGraphLayout layout;
    QSet<std::pair<QString, int>> wired;
    for (const ShaderGraphEdge &edge : graph.edges) {
        wired.insert({edge.fromNode, edge.fromPort});
        wired.insert({edge.toNode, edge.toPort});
    }

    for (const ShaderGraphNode &node : graph.nodes) {
        if (!node.context.isEmpty())
            continue;
        const QList<int> shown = shownPortsOf(node, wired);
        layout.shownPorts.insert(node.id, shown);
        QHash<int, QPointF> &pins = layout.pins[node.id];
        if (node.type == QLatin1StringView("RedirectNodeData")) {
            const QRectF box(node.rect.topLeft(), QSizeF(metrics.redirect * 2, metrics.redirect));
            layout.nodes.insert(node.id, box);
            for (const ShaderGraphPort &port : node.ports)
                pins.insert(port.id, QPointF(port.output ? box.right() - metrics.pinInset : box.left() + metrics.pinInset, box.center().y()));
            continue;
        }
        qreal inputWidth = 0;
        qreal outputWidth = 0;
        int inputs = 0;
        int outputs = 0;
        for (const int id : shown) {
            const ShaderGraphPort *port = node.port(id);
            (port->output ? outputWidth : inputWidth) = std::max(port->output ? outputWidth : inputWidth, textWidth(port->name));
            ++(port->output ? outputs : inputs);
        }
        const qreal portsWidth = inputWidth + outputWidth + metrics.gap + 2 * (metrics.pinInset * 2);
        const qreal width = std::max({node.rect.width(), textWidth(node.title) + 2 * metrics.padding, portsWidth});
        const int rows = std::max(inputs, outputs);
        const qreal height = metrics.header + (rows > 0 ? rows * metrics.row + metrics.padding : 0);
        const QRectF box(node.rect.topLeft(), QSizeF(width, height));
        layout.nodes.insert(node.id, box);
        int input = 0;
        int output = 0;
        for (const int id : shown) {
            const bool isOutput = node.port(id)->output;
            const int row = isOutput ? output++ : input++;
            const qreal y = box.top() + metrics.header + metrics.padding / 2 + (row + 0.5) * metrics.row;
            pins.insert(id, QPointF(isOutput ? box.right() - metrics.pinInset : box.left() + metrics.pinInset, y));
        }
    }

    // The master stack: Vertex above Fragment, each a box of blocks, the second moved down if
    // the first grew into it.
    const auto layOutStack = [&](const ShaderGraphStack &stack, QPointF topLeft) {
        const QRectF box(topLeft, QSizeF(metrics.stackWidth, metrics.stackHeader + stack.blocks.size() * metrics.block + metrics.padding));
        for (qsizetype i = 0; i < stack.blocks.size(); ++i) {
            const QString &id = stack.blocks.at(i);
            const ShaderGraphNode *block = graph.node(id);
            if (!block)
                continue;
            const QRectF blockBox(box.left() + metrics.padding / 2, box.top() + metrics.stackHeader + i * metrics.block,
                                  box.width() - metrics.padding, metrics.block - 4);
            layout.nodes.insert(id, blockBox);
            QList<int> shown;
            for (const ShaderGraphPort &port : block->ports) {
                if (!port.hidden && !port.output) {
                    shown.append(port.id);
                    layout.pins[id].insert(port.id, QPointF(blockBox.left() + metrics.pinInset, blockBox.center().y()));
                }
            }
            layout.shownPorts.insert(id, shown);
        }
        return box;
    };
    if (!graph.subGraph && !graph.legacy) {
        layout.vertex = layOutStack(graph.vertex, graph.vertex.position);
        QPointF fragmentAt = graph.fragment.position;
        const bool besideEachOther = fragmentAt.x() >= layout.vertex.right() || fragmentAt.x() + metrics.stackWidth <= layout.vertex.left();
        if (!besideEachOther && fragmentAt.y() < layout.vertex.bottom() + metrics.stackGap && fragmentAt.y() + metrics.stackGap > layout.vertex.top())
            fragmentAt.setY(layout.vertex.bottom() + metrics.stackGap);
        layout.fragment = layOutStack(graph.fragment, fragmentAt);
    }

    for (const ShaderGraphNote &note : graph.notes)
        layout.notes.insert(note.id, QRectF(note.rect.topLeft(), note.rect.size().expandedTo(QSizeF(100, 60))));

    for (const ShaderGraphGroup &group : graph.groups) {
        QRectF members;
        for (const ShaderGraphNode &node : graph.nodes) {
            if (node.group == group.id && layout.nodes.contains(node.id))
                members = members.united(layout.nodes.value(node.id));
        }
        for (const ShaderGraphNote &note : graph.notes) {
            if (note.group == group.id)
                members = members.united(layout.notes.value(note.id));
        }
        const qreal titleWidth = textWidth(group.title) + 2 * metrics.groupMargin;
        QRectF box = members.isNull() ? QRectF(group.position, QSizeF(titleWidth, metrics.groupHeader + metrics.groupMargin))
                                      : members.adjusted(-metrics.groupMargin, -metrics.groupHeader, metrics.groupMargin, metrics.groupMargin);
        box.setWidth(std::max(box.width(), titleWidth));
        layout.groups.insert(group.id, box);
    }

    for (const QRectF &box : std::as_const(layout.nodes))
        layout.bounds = layout.bounds.united(box);
    for (const QRectF &box : std::as_const(layout.groups))
        layout.bounds = layout.bounds.united(box);
    for (const QRectF &box : std::as_const(layout.notes))
        layout.bounds = layout.bounds.united(box);
    if (!graph.subGraph && !graph.legacy)
        layout.bounds = layout.bounds.united(layout.vertex).united(layout.fragment);
    return layout;
}

QString ShaderGraphs::numbersText(const QList<double> &numbers)
{
    QStringList parts;
    for (const double number : numbers)
        parts.append(numberText(number));
    return parts.join(QStringLiteral(", "));
}

QString ShaderGraphs::wordsOf(const QString &name)
{
    QString source = name.section(QLatin1Char('.'), -1);
    if (source.startsWith(QLatin1StringView("m_")))
        source = source.mid(2);
    QString words;
    for (qsizetype i = 0; i < source.size(); ++i) {
        const QChar c = source.at(i);
        if (c == QLatin1Char('_')) {
            words += QLatin1Char(' ');
            continue;
        }
        if (i > 0 && c.isUpper()) {
            const QChar previous = source.at(i - 1);
            const bool nextLower = i + 1 < source.size() && source.at(i + 1).isLower();
            if (previous.isLower() || previous.isDigit() || (previous.isUpper() && nextLower))
                words += QLatin1Char(' ');
        }
        words += c;
    }
    words = words.simplified();
    if (!words.isEmpty())
        words[0] = words.at(0).toUpper();
    return words;
}

} // namespace gitease::core
