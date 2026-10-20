#include "core/preview/ShaderGraph.h"
#include "core/preview/UnityMaterial.h"
#include "support/ShaderGraphDemo.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTest>

using namespace gitease::core;

namespace {

/// A reference to another object, as Unity writes it.
QJsonObject ref(const QString &id)
{
    return QJsonObject{{QStringLiteral("m_Id"), id}};
}

/// A list of references.
QJsonArray refs(const QStringList &ids)
{
    QJsonArray list;
    for (const QString &id : ids)
        list.append(ref(id));
    return list;
}

/// A slot object.
QJsonObject slot(const QString &objectId, const QString &type, int id, const QString &name, bool output,
                 const QJsonValue &value = {})
{
    QJsonObject object{{QStringLiteral("m_SGVersion"), 0},
                       {QStringLiteral("m_Type"), QStringLiteral("UnityEditor.ShaderGraph.") + type},
                       {QStringLiteral("m_ObjectId"), objectId},
                       {QStringLiteral("m_Id"), id},
                       {QStringLiteral("m_DisplayName"), name},
                       {QStringLiteral("m_SlotType"), output ? 1 : 0},
                       {QStringLiteral("m_Hidden"), false}};
    if (!value.isUndefined())
        object.insert(QStringLiteral("m_Value"), value);
    return object;
}

/// A node object at `x`, `y`.
QJsonObject node(const QString &objectId, const QString &type, const QString &name, double x, double y,
                 const QStringList &slotIds, const QString &group = {})
{
    return QJsonObject{
        {QStringLiteral("m_SGVersion"), 0},
        {QStringLiteral("m_Type"), QStringLiteral("UnityEditor.ShaderGraph.") + type},
        {QStringLiteral("m_ObjectId"), objectId},
        {QStringLiteral("m_Group"), ref(group)},
        {QStringLiteral("m_Name"), name},
        {QStringLiteral("m_DrawState"),
         QJsonObject{{QStringLiteral("m_Expanded"), true},
                     {QStringLiteral("m_Position"), QJsonObject{{QStringLiteral("serializedVersion"), QStringLiteral("2")},
                                                                {QStringLiteral("x"), x}, {QStringLiteral("y"), y},
                                                                {QStringLiteral("width"), 130.0}, {QStringLiteral("height"), 100.0}}}}},
        {QStringLiteral("m_Slots"), refs(slotIds)},
        {QStringLiteral("synonyms"), QJsonArray()},
        {QStringLiteral("m_Precision"), 0},
    };
}

/// A vector value {x, y, z, w}.
QJsonObject xyzw(double x, double y, double z, double w)
{
    return QJsonObject{{QStringLiteral("x"), x}, {QStringLiteral("y"), y}, {QStringLiteral("z"), z}, {QStringLiteral("w"), w}};
}

/// An edge from `from`'s port to `to`'s port.
QJsonObject edge(const QString &from, int fromPort, const QString &to, int toPort)
{
    return QJsonObject{
        {QStringLiteral("m_OutputSlot"), QJsonObject{{QStringLiteral("m_Node"), ref(from)}, {QStringLiteral("m_SlotId"), fromPort}}},
        {QStringLiteral("m_InputSlot"), QJsonObject{{QStringLiteral("m_Node"), ref(to)}, {QStringLiteral("m_SlotId"), toPort}}},
    };
}

/// A small URP graph the way Unity writes it: a colour property, a Multiply, a Base Color block
/// in the Fragment stack, a group and a sticky note. `multiplyB` is the Multiply's own B value,
/// `wired` connects the Multiply to the block, `extraNode` adds a One Minus node.
QByteArray writeGraph(double multiplyB = 2.0, bool wired = true, bool extraNode = false, double multiplyX = -400,
                      const QString &lineEnd = QStringLiteral("\n"))
{
    QStringList nodes{QStringLiteral("prop-node"), QStringLiteral("multiply"), QStringLiteral("block-color")};
    if (extraNode)
        nodes.append(QStringLiteral("one-minus"));
    QJsonArray edges{edge(QStringLiteral("prop-node"), 0, QStringLiteral("multiply"), 0)};
    if (wired)
        edges.append(edge(QStringLiteral("multiply"), 2, QStringLiteral("block-color"), 0));

    QJsonObject root{
        {QStringLiteral("m_SGVersion"), 3},
        {QStringLiteral("m_Type"), QStringLiteral("UnityEditor.ShaderGraph.GraphData")},
        {QStringLiteral("m_ObjectId"), QStringLiteral("root")},
        {QStringLiteral("m_Properties"), refs({QStringLiteral("tint")})},
        {QStringLiteral("m_Keywords"), QJsonArray()},
        {QStringLiteral("m_Dropdowns"), QJsonArray()},
        {QStringLiteral("m_Nodes"), refs(nodes)},
        {QStringLiteral("m_GroupDatas"), refs({QStringLiteral("group")})},
        {QStringLiteral("m_StickyNoteDatas"), refs({QStringLiteral("note")})},
        {QStringLiteral("m_Edges"), edges},
        {QStringLiteral("m_VertexContext"), QJsonObject{{QStringLiteral("m_Position"), QJsonObject{{QStringLiteral("x"), 0.0}, {QStringLiteral("y"), 0.0}}},
                                                        {QStringLiteral("m_Blocks"), QJsonArray()}}},
        {QStringLiteral("m_FragmentContext"), QJsonObject{{QStringLiteral("m_Position"), QJsonObject{{QStringLiteral("x"), 0.0}, {QStringLiteral("y"), 10.0}}},
                                                          {QStringLiteral("m_Blocks"), refs({QStringLiteral("block-color")})}}},
        {QStringLiteral("m_Path"), QStringLiteral("Shader Graphs")},
        {QStringLiteral("m_OutputNode"), ref(QString())},
        {QStringLiteral("m_ActiveTargets"), refs({QStringLiteral("target")})},
    };

    QList<QJsonObject> objects{
        [] {
            QJsonObject object = node(QStringLiteral("prop-node"), QStringLiteral("PropertyNode"), QStringLiteral("Property"), -700, 0,
                                      {QStringLiteral("s-prop")}, QStringLiteral("group"));
            object.insert(QStringLiteral("m_Property"), ref(QStringLiteral("tint")));
            return object;
        }(),
        slot(QStringLiteral("s-prop"), QStringLiteral("Vector4MaterialSlot"), 0, QStringLiteral("Tint"), true, xyzw(0, 0, 0, 0)),
        node(QStringLiteral("multiply"), QStringLiteral("MultiplyNode"), QStringLiteral("Multiply"), multiplyX, 0,
             {QStringLiteral("s-a"), QStringLiteral("s-b"), QStringLiteral("s-out")}, QStringLiteral("group")),
        slot(QStringLiteral("s-a"), QStringLiteral("DynamicVectorMaterialSlot"), 0, QStringLiteral("A"), false, xyzw(0, 0, 0, 0)),
        slot(QStringLiteral("s-b"), QStringLiteral("DynamicVectorMaterialSlot"), 1, QStringLiteral("B"), false, xyzw(multiplyB, 2, 2, 2)),
        slot(QStringLiteral("s-out"), QStringLiteral("DynamicVectorMaterialSlot"), 2, QStringLiteral("Out"), true, xyzw(0, 0, 0, 0)),
        [] {
            QJsonObject object = node(QStringLiteral("block-color"), QStringLiteral("BlockNode"), QStringLiteral("SurfaceDescription.BaseColor"), 0, 0,
                                      {QStringLiteral("s-color")});
            object.insert(QStringLiteral("m_SerializedDescriptor"), QStringLiteral("SurfaceDescription.BaseColor"));
            return object;
        }(),
        [] {
            QJsonObject object = slot(QStringLiteral("s-color"), QStringLiteral("ColorRGBMaterialSlot"), 0, QStringLiteral("Base Color"), false,
                                      QJsonObject{{QStringLiteral("x"), 0.5}, {QStringLiteral("y"), 0.5}, {QStringLiteral("z"), 0.5}});
            object.insert(QStringLiteral("m_ColorMode"), 0);
            return object;
        }(),
        QJsonObject{{QStringLiteral("m_SGVersion"), 3},
                    {QStringLiteral("m_Type"), QStringLiteral("UnityEditor.ShaderGraph.Internal.ColorShaderProperty")},
                    {QStringLiteral("m_ObjectId"), QStringLiteral("tint")},
                    {QStringLiteral("m_Name"), QStringLiteral("Tint")},
                    {QStringLiteral("m_DefaultReferenceName"), QStringLiteral("_Tint")},
                    {QStringLiteral("m_OverrideReferenceName"), QString()},
                    {QStringLiteral("m_Value"), QJsonObject{{QStringLiteral("r"), 1.0}, {QStringLiteral("g"), 0.5}, {QStringLiteral("b"), 0.0}, {QStringLiteral("a"), 1.0}}}},
        QJsonObject{{QStringLiteral("m_SGVersion"), 0},
                    {QStringLiteral("m_Type"), QStringLiteral("UnityEditor.ShaderGraph.GroupData")},
                    {QStringLiteral("m_ObjectId"), QStringLiteral("group")},
                    {QStringLiteral("m_Title"), QStringLiteral("Tinting")},
                    {QStringLiteral("m_Position"), QJsonObject{{QStringLiteral("x"), -720.0}, {QStringLiteral("y"), -40.0}}}},
        QJsonObject{{QStringLiteral("m_SGVersion"), 0},
                    {QStringLiteral("m_Type"), QStringLiteral("UnityEditor.ShaderGraph.StickyNoteData")},
                    {QStringLiteral("m_ObjectId"), QStringLiteral("note")},
                    {QStringLiteral("m_Title"), QStringLiteral("Remember")},
                    {QStringLiteral("m_Content"), QStringLiteral("Keep the tint\n\nsubtle {really}")},
                    {QStringLiteral("m_TextSize"), 0},
                    {QStringLiteral("m_Theme"), 0},
                    {QStringLiteral("m_Position"), QJsonObject{{QStringLiteral("x"), -700.0}, {QStringLiteral("y"), 300.0},
                                                               {QStringLiteral("width"), 200.0}, {QStringLiteral("height"), 160.0}}},
                    {QStringLiteral("m_Group"), ref(QString())}},
        QJsonObject{{QStringLiteral("m_SGVersion"), 0},
                    {QStringLiteral("m_Type"), QStringLiteral("UnityEditor.Rendering.Universal.ShaderGraph.UniversalTarget")},
                    {QStringLiteral("m_ObjectId"), QStringLiteral("target")},
                    {QStringLiteral("m_ActiveSubTarget"), ref(QStringLiteral("lit"))},
                    {QStringLiteral("m_SurfaceType"), 0},
                    {QStringLiteral("m_AlphaClip"), false}},
        QJsonObject{{QStringLiteral("m_SGVersion"), 0},
                    {QStringLiteral("m_Type"), QStringLiteral("UnityEditor.Rendering.Universal.ShaderGraph.UniversalLitSubTarget")},
                    {QStringLiteral("m_ObjectId"), QStringLiteral("lit")},
                    {QStringLiteral("m_WorkflowMode"), 1}},
    };
    if (extraNode) {
        objects.append(node(QStringLiteral("one-minus"), QStringLiteral("OneMinusNode"), QStringLiteral("One Minus"), -200, 200,
                            {QStringLiteral("s-in"), QStringLiteral("s-out2")}));
        objects.append(slot(QStringLiteral("s-in"), QStringLiteral("DynamicVectorMaterialSlot"), 0, QStringLiteral("In"), false, xyzw(1, 1, 1, 1)));
        objects.append(slot(QStringLiteral("s-out2"), QStringLiteral("DynamicVectorMaterialSlot"), 1, QStringLiteral("Out"), true, xyzw(0, 0, 0, 0)));
    }

    // Unity writes the graph first, then every other object, each followed by a blank line.
    QByteArray text = QJsonDocument(root).toJson(QJsonDocument::Indented) + "\n";
    for (const QJsonObject &object : objects)
        text += QJsonDocument(object).toJson(QJsonDocument::Indented) + "\n";
    if (lineEnd != QLatin1StringView("\n"))
        text.replace("\n", lineEnd.toUtf8());
    return text;
}

} // namespace

class TestShaderGraph : public QObject {
    Q_OBJECT
private slots:
    void knowsShaderGraphFiles()
    {
        QVERIFY(ShaderGraphs::isShaderGraphPath(QStringLiteral("Assets/Water.shadergraph")));
        QVERIFY(ShaderGraphs::isShaderGraphPath(QStringLiteral("Assets/Sub Graphs/Ramp.ShaderSubGraph")));
        QVERIFY(!ShaderGraphs::isShaderGraphPath(QStringLiteral("Assets/Water.shader")));
        QVERIFY(!ShaderGraphs::isShaderGraphPath(QStringLiteral("Assets/Water.mat")));
    }

    void readsNodesPortsAndWires()
    {
        const ShaderGraph graph = ShaderGraphs::parse(writeGraph());
        QVERIFY(graph.ok);
        QVERIFY(!graph.subGraph);
        QCOMPARE(graph.path, QStringLiteral("Shader Graphs"));
        QCOMPARE(graph.nodes.size(), 3);

        const ShaderGraphNode *multiply = graph.node(QStringLiteral("multiply"));
        QVERIFY(multiply);
        QCOMPARE(multiply->type, QStringLiteral("MultiplyNode"));
        QCOMPARE(multiply->title, QStringLiteral("Multiply"));
        QCOMPARE(multiply->rect, QRectF(-400, 0, 130, 100));
        QCOMPARE(multiply->group, QStringLiteral("group"));
        QCOMPARE(multiply->ports.size(), 3);
        const ShaderGraphPort *b = multiply->port(1);
        QVERIFY(b);
        QCOMPARE(b->name, QStringLiteral("B"));
        QVERIFY(!b->output);
        QCOMPARE(b->type, ShaderValueType::Dynamic);
        QCOMPARE(b->value, (QList<double>{2, 2, 2, 2}));
        QVERIFY(multiply->port(2)->output);
        QCOMPARE(multiply->settings, (QList<std::pair<QString, QString>>{{QStringLiteral("m_Precision"), QStringLiteral("0")}}));

        // A property node takes its property's name; a block its port's name and its stack.
        QCOMPARE(graph.node(QStringLiteral("prop-node"))->title, QStringLiteral("Tint"));
        const ShaderGraphNode *block = graph.node(QStringLiteral("block-color"));
        QCOMPARE(block->title, QStringLiteral("Base Color"));
        QCOMPARE(block->context, QStringLiteral("fragment"));
        QVERIFY(block->ports.first().isColor);
        QCOMPARE(block->ports.first().type, ShaderValueType::Vector3);
        QCOMPARE(block->ports.first().value, (QList<double>{0.5, 0.5, 0.5}));
        QCOMPARE(graph.fragment.blocks, QStringList{QStringLiteral("block-color")});

        QCOMPARE(graph.edges.size(), 2);
        QCOMPARE(graph.edges.at(1), (ShaderGraphEdge{QStringLiteral("multiply"), 2, QStringLiteral("block-color"), 0}));

        QCOMPARE(graph.inputs.size(), 1);
        const ShaderGraphInput &tint = graph.inputs.first();
        QCOMPARE(tint.kind, QStringLiteral("property"));
        QCOMPARE(tint.reference, QStringLiteral("_Tint"));
        QCOMPARE(tint.type, ShaderValueType::Vector4);
        QVERIFY(tint.isColor);
        QCOMPARE(tint.value, QStringLiteral("1, 0.5, 0, 1"));

        QCOMPARE(graph.groups.size(), 1);
        QCOMPARE(graph.groups.first().title, QStringLiteral("Tinting"));
        QCOMPARE(graph.notes.size(), 1);
        QCOMPARE(graph.notes.first().content, QStringLiteral("Keep the tint\n\nsubtle {really}"));

        QCOMPARE(graph.targets.size(), 1);
        QCOMPARE(graph.targets.first().type, QStringLiteral("UniversalTarget"));
        QCOMPARE(graph.targets.first().subTarget, QStringLiteral("UniversalLitSubTarget"));
        QVERIFY(graph.targets.first().settings.contains(std::pair(QStringLiteral("m_WorkflowMode"), QStringLiteral("1"))));
        QVERIFY(graph.targets.first().settings.contains(std::pair(QStringLiteral("m_AlphaClip"), QStringLiteral("false"))));
    }

    void readsWindowsLineEndings()
    {
        const ShaderGraph graph = ShaderGraphs::parse(writeGraph(2.0, true, false, -400, QStringLiteral("\r\n")));
        QVERIFY(graph.ok);
        QCOMPARE(graph.nodes.size(), 3);
        QCOMPARE(graph.notes.first().content, QStringLiteral("Keep the tint\n\nsubtle {really}"));
    }

    void refusesWhatIsNotAGraph()
    {
        QVERIFY(!ShaderGraphs::parse({}).ok);
        QVERIFY(!ShaderGraphs::parse("Shader \"Custom/Water\" { }").ok);
        QVERIFY(!ShaderGraphs::parse("{\"m_Type\": \"UnityEditor.ShaderGraph.GraphData\", \"m_Nodes\": [").ok);
        QVERIFY(!ShaderGraphs::parse("{\"name\": \"package\"}").ok);
        QVERIFY(!ShaderGraphs::parse("}{").ok);
        // Shader Graph before 10 wrote one object; one that has it next to more objects is neither.
        QVERIFY(!ShaderGraphs::parse("{\"m_SerializableNodes\": []}\n{\"m_ObjectId\": \"x\"}").ok);
        QVERIFY(ShaderGraphs::parse("{\"m_SerializableNodes\": [], \"m_SerializableEdges\": []}").ok);
    }

    /// A graph from before Shader Graph 10 (Unity 2020.1 and older) reads into the same shapes:
    /// nodes and their ports from inside their strings, the master node as an ordinary node, the
    /// property by its guid, the group, the note, and the wires that find both ends.
    void readsGraphsFromBeforeShaderGraph10()
    {
        const ShaderGraph graph = ShaderGraphs::parse(gitease::test::legacyShaderGraph());
        QVERIFY(graph.ok);
        QVERIFY(graph.legacy);
        QVERIFY(!graph.subGraph);
        QCOMPARE(graph.path, QStringLiteral("Shader Graphs"));
        QCOMPARE(graph.masterNode, QStringLiteral("master"));
        QCOMPARE(graph.nodes.size(), 3);
        QVERIFY(graph.vertex.blocks.isEmpty() && graph.fragment.blocks.isEmpty());

        const ShaderGraphNode *master = graph.node(QStringLiteral("master"));
        QVERIFY(master);
        QCOMPARE(master->type, QStringLiteral("PBRMasterNode"));
        QCOMPARE(master->title, QStringLiteral("PBR Master"));
        QVERIFY(master->context.isEmpty());
        QVERIFY(master->group.isEmpty()); // all zeros is no group
        QCOMPARE(master->port(9)->binding, QStringLiteral("position"));
        QVERIFY(master->port(0)->isColor);
        QCOMPARE(master->port(0)->value, (QList<double>{0.5, 0.5, 0.5}));
        const auto setting = [&](const QString &name) {
            for (const auto &[key, value] : master->settings) {
                if (key == name)
                    return value;
            }
            return QStringLiteral("(missing)");
        };
        QCOMPARE(setting(QStringLiteral("m_TwoSided")), QStringLiteral("false"));
        QCOMPARE(setting(QStringLiteral("m_SerializableSubShaders")), QStringLiteral("(missing)"));
        QCOMPARE(setting(QStringLiteral("m_GuidSerialized")), QStringLiteral("(missing)"));

        const ShaderGraphNode *multiply = graph.node(QStringLiteral("multiply"));
        QCOMPARE(multiply->rect, QRectF(-400, 0, 130, 100));
        QCOMPARE(multiply->port(1)->value, (QList<double>{2, 2, 2, 2}));
        QVERIFY(multiply->port(2)->output);
        QCOMPARE(multiply->group, graph.groups.first().id);

        const ShaderGraphNode *property = graph.node(QStringLiteral("prop-node"));
        QCOMPARE(property->title, QStringLiteral("Tint")); // named after its property
        QCOMPARE(graph.inputs.size(), 1);
        const ShaderGraphInput &tint = graph.inputs.first();
        QCOMPARE(tint.id, property->input);
        QCOMPARE(tint.reference, QStringLiteral("_Tint"));
        QVERIFY(tint.isColor);
        QCOMPARE(tint.value, QStringLiteral("1, 0.5, 0, 1"));

        QCOMPARE(graph.edges.size(), 2); // the wire from a node that isn't there is dropped
        QCOMPARE(graph.groups.first().title, QStringLiteral("Tinting"));
        QCOMPARE(graph.notes.size(), 1);
        QVERIFY(graph.notes.first().group.isEmpty());
        QCOMPARE(graph.notes.first().rect, QRectF(-700, 300, 200, 160));

        // No stack is laid out; the master node gets pins like any node.
        const ShaderGraphLayout layout = ShaderGraphs::layOut(graph, {}, [](const QString &text) { return text.size() * 7.0; });
        QVERIFY(layout.vertex.isNull() && layout.fragment.isNull());
        QVERIFY(layout.pins.value(QStringLiteral("master")).contains(0));
        QVERIFY(layout.groups.value(graph.groups.first().id).contains(layout.nodes.value(QStringLiteral("multiply"))));
    }

    void findsWhatChangedInAGraphFromBeforeShaderGraph10()
    {
        const ShaderGraph before = ShaderGraphs::parse(gitease::test::legacyShaderGraph());
        QVERIFY(ShaderGraphs::compare(before, before).isEmpty());
        const ShaderGraphChanges changes = ShaderGraphs::compare(before, ShaderGraphs::parse(gitease::test::legacyShaderGraph(3.0, true)));
        QCOMPARE(changes.nodesChanged, 2);
        QCOMPARE(changes.nodes.value(QStringLiteral("multiply")).fields.first().what, ShaderGraphFieldChange::What::Port);
        const ShaderGraphFieldChange twoSided = changes.nodes.value(QStringLiteral("master")).fields.first();
        QCOMPARE(twoSided.name, QStringLiteral("m_TwoSided"));
        QCOMPARE(twoSided.now, QStringLiteral("true"));
    }

    /// A material on a graph from before Shader Graph 10 follows what is wired into its master
    /// node's ports, and the master node's own settings.
    void aMaterialFollowsAGraphFromBeforeShaderGraph10()
    {
        const UnityShader shader = UnityMaterials::parseShader(QStringLiteral("Tint.shadergraph"), gitease::test::legacyShaderGraph(2.0, true));
        QVERIFY(shader.ok);
        QVERIFY(!shader.unlit);
        QVERIFY(!shader.specular);
        QVERIFY(shader.doubleSided);
        QCOMPARE(shader.baseColor, QStringList{QStringLiteral("_Tint")});
        QVERIFY(shader.metallic.isEmpty()); // wired from nothing
    }

    void dropsWiresToNodesThatAreNotThere()
    {
        QByteArray text = writeGraph();
        text.replace("\"m_Edges\": [", "\"m_Edges\": [{\"m_OutputSlot\": {\"m_Node\": {\"m_Id\": \"gone\"}, \"m_SlotId\": 0},"
                                       " \"m_InputSlot\": {\"m_Node\": {\"m_Id\": \"multiply\"}, \"m_SlotId\": 1}},");
        const ShaderGraph graph = ShaderGraphs::parse(text);
        QVERIFY(graph.ok);
        QCOMPARE(graph.edges.size(), 2);
    }

    void findsNothingBetweenTheSameGraph()
    {
        const ShaderGraph graph = ShaderGraphs::parse(writeGraph());
        QVERIFY(ShaderGraphs::compare(graph, graph).isEmpty());
    }

    void findsWhatChanged()
    {
        const ShaderGraph before = ShaderGraphs::parse(writeGraph(2.0, true, false, -400));
        const ShaderGraph now = ShaderGraphs::parse(writeGraph(3.0, false, true, -350));
        const ShaderGraphChanges changes = ShaderGraphs::compare(before, now);
        QVERIFY(!changes.isEmpty());

        QCOMPARE(changes.nodesAdded, 1);
        QCOMPARE(changes.nodes.value(QStringLiteral("one-minus")).change, ShaderGraphChange::Added);
        QCOMPARE(changes.nodesChanged, 1);
        const ShaderGraphItemChange multiply = changes.nodes.value(QStringLiteral("multiply"));
        QCOMPARE(multiply.change, ShaderGraphChange::Changed);
        QVERIFY(multiply.moved);
        QCOMPARE(multiply.fields.size(), 1);
        QCOMPARE(multiply.fields.first().what, ShaderGraphFieldChange::What::Port);
        QCOMPARE(multiply.fields.first().name, QStringLiteral("B"));
        QCOMPARE(multiply.fields.first().before, QStringLiteral("2, 2, 2, 2"));
        QCOMPARE(multiply.fields.first().now, QStringLiteral("3, 2, 2, 2"));
        QVERIFY(!changes.nodes.contains(QStringLiteral("prop-node")));
        QVERIFY(!changes.nodes.contains(QStringLiteral("block-color")));

        QCOMPARE(changes.edgesRemoved, (QSet<QString>{ShaderGraphEdge{QStringLiteral("multiply"), 2, QStringLiteral("block-color"), 0}.key()}));
        QVERIFY(changes.edgesAdded.isEmpty());

        // Back the other way the node is removed, and only moving it is a move.
        const ShaderGraphChanges back = ShaderGraphs::compare(now, before);
        QCOMPARE(back.nodesRemoved, 1);
        QCOMPARE(back.nodes.value(QStringLiteral("one-minus")).change, ShaderGraphChange::Removed);
        const ShaderGraphChanges moved = ShaderGraphs::compare(before, ShaderGraphs::parse(writeGraph(2.0, true, false, -300)));
        QCOMPARE(moved.nodesMoved, 1);
        QCOMPARE(moved.nodesChanged, 0);
        QCOMPARE(moved.nodes.value(QStringLiteral("multiply")).change, ShaderGraphChange::Moved);
    }

    void putsWhatWasRemovedBackForTheChangesView()
    {
        const ShaderGraph before = ShaderGraphs::parse(writeGraph(2.0, true, true));
        const ShaderGraph now = ShaderGraphs::parse(writeGraph(2.0, false, false));
        const ShaderGraph both = ShaderGraphs::combined(before, now);
        QCOMPARE(both.nodes.size(), 4);
        QVERIFY(both.node(QStringLiteral("one-minus")));
        QCOMPARE(both.edges.size(), 2); // the removed wire is drawn too
        // Only a new or a deleted graph: the side there is.
        QCOMPARE(ShaderGraphs::combined(before, ShaderGraph()).nodes.size(), 4);
    }

    void laysOutNodesStacksAndGroups()
    {
        const ShaderGraph graph = ShaderGraphs::parse(writeGraph());
        const ShaderGraphMetrics metrics;
        const ShaderGraphLayout layout = ShaderGraphs::layOut(graph, metrics, [](const QString &text) { return text.size() * 7.0; });

        // A node keeps Unity's place and at least Unity's width; a row per port pair.
        const QRectF multiply = layout.nodes.value(QStringLiteral("multiply"));
        QCOMPARE(multiply.topLeft(), QPointF(-400, 0));
        QVERIFY(multiply.width() >= 130);
        QCOMPARE(multiply.height(), metrics.header + 2 * metrics.row + metrics.padding);
        const QPointF a = layout.pins.value(QStringLiteral("multiply")).value(0);
        const QPointF out = layout.pins.value(QStringLiteral("multiply")).value(2);
        QCOMPARE(a.x(), multiply.left() + metrics.pinInset);
        QCOMPARE(out.x(), multiply.right() - metrics.pinInset);
        QCOMPARE(out.y(), a.y()); // first input and first output share a row
        QCOMPARE(layout.shownPorts.value(QStringLiteral("multiply")), (QList<int>{0, 1, 2}));

        // Fragment would overlap the empty Vertex stack, so it moves below it.
        QVERIFY(layout.fragment.top() >= layout.vertex.bottom() + metrics.stackGap);
        const QRectF block = layout.nodes.value(QStringLiteral("block-color"));
        QVERIFY(layout.fragment.contains(block));
        QVERIFY(layout.pins.value(QStringLiteral("block-color")).contains(0));

        // The group wraps its members with room for its title.
        const QRectF group = layout.groups.value(QStringLiteral("group"));
        QVERIFY(group.contains(multiply));
        QVERIFY(group.contains(layout.nodes.value(QStringLiteral("prop-node"))));
        QVERIFY(layout.bounds.contains(group));
        QVERIFY(layout.bounds.contains(layout.notes.value(QStringLiteral("note"))));
    }

    void collapsedNodesShowOnlyWiredPorts()
    {
        QByteArray text = writeGraph();
        // Collapse the Multiply: only A (wired from the property) and Out (wired to the block) stay.
        // Keys are written in name order, so the draw state comes before the id: start at the object.
        const qsizetype at = text.lastIndexOf("\n{", text.indexOf("\"m_ObjectId\": \"multiply\""));
        const qsizetype expanded = text.indexOf("\"m_Expanded\": true", at);
        text.replace(expanded, qsizetype(sizeof("\"m_Expanded\": true") - 1), "\"m_Expanded\": false");
        const ShaderGraph graph = ShaderGraphs::parse(text);
        QVERIFY(!graph.node(QStringLiteral("multiply"))->expanded);
        const ShaderGraphLayout layout = ShaderGraphs::layOut(graph, {}, [](const QString &) { return 10.0; });
        QCOMPARE(layout.shownPorts.value(QStringLiteral("multiply")), (QList<int>{0, 2}));
    }

    /// Real graphs from a folder named by GITEASE_SHADER_GRAPHS, when there is one: every file
    /// reads, every wire finds both ends and the layout has room for everything.
    void readsRealGraphsWhenGiven()
    {
        const QString folder = qEnvironmentVariable("GITEASE_SHADER_GRAPHS");
        if (folder.isEmpty())
            QSKIP("GITEASE_SHADER_GRAPHS names no folder of real graphs");
        const QStringList files = QDir(folder).entryList({QStringLiteral("*.shadergraph"), QStringLiteral("*.shadersubgraph")}, QDir::Files);
        QVERIFY(!files.isEmpty());
        for (const QString &name : files) {
            QFile file(QDir(folder).filePath(name));
            QVERIFY(file.open(QIODevice::ReadOnly));
            const ShaderGraph graph = ShaderGraphs::parse(file.readAll());
            QVERIFY2(graph.ok, qPrintable(name));
            QVERIFY2(!graph.nodes.isEmpty(), qPrintable(name));
            const ShaderGraphLayout layout = ShaderGraphs::layOut(graph, {}, [](const QString &text) { return text.size() * 7.0; });
            for (const ShaderGraphEdge &edge : graph.edges) {
                QVERIFY2(layout.pins.value(edge.fromNode).contains(edge.fromPort), qPrintable(name + QLatin1Char(' ') + edge.key()));
                QVERIFY2(layout.pins.value(edge.toNode).contains(edge.toPort), qPrintable(name + QLatin1Char(' ') + edge.key()));
            }
            QVERIFY(ShaderGraphs::compare(graph, graph).isEmpty());
            qInfo("%s: %lld nodes, %lld wires, %lld inputs, %lld groups", qPrintable(name), qlonglong(graph.nodes.size()),
                  qlonglong(graph.edges.size()), qlonglong(graph.inputs.size()), qlonglong(graph.groups.size()));
        }
    }

    /// The made-up graph the pictures use changes the way its description says.
    void demoGraphChangesAsDescribed()
    {
        const ShaderGraph before = ShaderGraphs::parse(gitease::test::demoShaderGraph(false));
        const ShaderGraph now = ShaderGraphs::parse(gitease::test::demoShaderGraph(true));
        QVERIFY(before.ok && now.ok);
        const ShaderGraphChanges changes = ShaderGraphs::compare(before, now);
        QCOMPARE(changes.nodesAdded, 1);
        QCOMPARE(changes.nodesRemoved, 1);
        QCOMPARE(changes.nodesMoved, 1);
        QCOMPARE(changes.nodesChanged, 2); // the fresnel's power and the smoothness block
        QCOMPARE(changes.edgesAdded.size(), 2);
        QCOMPARE(changes.edgesRemoved.size(), 1);
        QCOMPARE(changes.inputs.size(), 1);
        QCOMPARE(changes.notes.size(), 1);
        QVERIFY(changes.targets.isEmpty());
        QCOMPARE(now.node(QStringLiteral("node-speed"))->title, QStringLiteral("Wave Speed"));
    }

    /// A material on a Shader Graph is drawn with the properties wired into the graph's blocks:
    /// the made-up ocean's Base Color is a blend of its deep and shallow colours, the nearest first
    /// in the file's order, and its normal map is "_WaveNormals" through a Sample Texture 2D.
    void aMaterialFollowsItsGraph()
    {
        const UnityShader shader = UnityMaterials::parseShader(QStringLiteral("Ocean.shadergraph"), gitease::test::demoShaderGraph(true));
        QVERIFY(shader.ok);
        QVERIFY(!shader.unlit);
        QCOMPARE(shader.baseColor, (QStringList{QStringLiteral("_DeepColour"), QStringLiteral("_ShallowColour")}));
        QCOMPARE(shader.normalMap, QStringLiteral("_WaveNormals"));
        QCOMPARE(shader.floats.value(QStringLiteral("_WaveSpeed")), 0.8);
        // A material that never changed the colour gets the graph's default; one that did, its own.
        const UnityMaterial untouched = UnityMaterials::withShader(UnityMaterials::parse("Material:\n  m_Name: Ocean\n"), shader);
        QCOMPARE(untouched.baseColor, (UnityColor{0.04, 0.18, 0.34, 1}));
        const UnityMaterial changed = UnityMaterials::withShader(
            UnityMaterials::parse("Material:\n  m_SavedProperties:\n    m_Colors:\n    - _DeepColour: {r: 1, g: 0, b: 0, a: 1}\n"), shader);
        QCOMPARE(changed.baseColor, (UnityColor{1, 0, 0, 1}));
        QVERIFY(!UnityMaterials::parseShader(QStringLiteral("Ocean.shadergraph"), "not a graph").ok);
    }

    void namesThingsInWords()
    {
        QCOMPARE(ShaderGraphs::wordsOf(QStringLiteral("SurfaceDescription.AlphaClipThreshold")), QStringLiteral("Alpha Clip Threshold"));
        QCOMPARE(ShaderGraphs::wordsOf(QStringLiteral("m_FunctionName")), QStringLiteral("Function Name"));
        QCOMPARE(ShaderGraphs::wordsOf(QStringLiteral("overrideHLSLDeclaration")), QStringLiteral("Override HLSL Declaration"));
        QCOMPARE(ShaderGraphs::numbersText({0.5, 1, 0.33333, -0.0001}), QStringLiteral("0.5, 1, 0.333, 0"));
    }
};

QTEST_GUILESS_MAIN(TestShaderGraph)
#include "tst_shadergraph.moc"
