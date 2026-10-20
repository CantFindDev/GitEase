#include "ShaderGraphDemo.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::test {
namespace {

/// The objects of the file, after the graph itself.
struct Writer {
    QList<QJsonObject> objects;
    QStringList nodes;

    static QJsonObject ref(const QString &id) { return QJsonObject{{QStringLiteral("m_Id"), id}}; }

    static QJsonObject vec(QList<double> numbers)
    {
        QJsonObject value;
        const char *names = "xyzw";
        for (qsizetype i = 0; i < numbers.size(); ++i)
            value.insert(QString(QLatin1Char(names[i])), numbers.at(i));
        return value;
    }

    static QJsonObject rgba(double r, double g, double b, double a)
    {
        return QJsonObject{{QStringLiteral("r"), r}, {QStringLiteral("g"), g}, {QStringLiteral("b"), b}, {QStringLiteral("a"), a}};
    }

    /// A slot of `node`; `extra` holds its value and anything else its kind writes.
    QString slot(const QString &node, const QString &type, int id, const QString &name, bool output, QJsonObject extra = {})
    {
        const QString objectId = node + QStringLiteral("-s") + QString::number(id);
        extra.insert(QStringLiteral("m_SGVersion"), 0);
        extra.insert(QStringLiteral("m_Type"), QStringLiteral("UnityEditor.ShaderGraph.") + type);
        extra.insert(QStringLiteral("m_ObjectId"), objectId);
        extra.insert(QStringLiteral("m_Id"), id);
        extra.insert(QStringLiteral("m_DisplayName"), name);
        extra.insert(QStringLiteral("m_SlotType"), output ? 1 : 0);
        extra.insert(QStringLiteral("m_Hidden"), false);
        extra.insert(QStringLiteral("m_ShaderOutputName"), QString(name).remove(QLatin1Char(' ')));
        extra.insert(QStringLiteral("m_StageCapability"), 3);
        objects.append(extra);
        return objectId;
    }

    /// A node at `x`, `y` with the slots `slotIds`; `extra` holds the fields its kind adds.
    void node(const QString &id, const QString &type, const QString &name, double x, double y, double width, const QStringList &slotIds,
              const QString &group = {}, QJsonObject extra = {})
    {
        QJsonArray slotRefs;
        for (const QString &slotId : slotIds)
            slotRefs.append(ref(slotId));
        extra.insert(QStringLiteral("m_SGVersion"), 0);
        extra.insert(QStringLiteral("m_Type"), QStringLiteral("UnityEditor.ShaderGraph.") + type);
        extra.insert(QStringLiteral("m_ObjectId"), id);
        extra.insert(QStringLiteral("m_Group"), ref(group));
        extra.insert(QStringLiteral("m_Name"), name);
        extra.insert(QStringLiteral("m_DrawState"),
                     QJsonObject{{QStringLiteral("m_Expanded"), true},
                                 {QStringLiteral("m_Position"), QJsonObject{{QStringLiteral("serializedVersion"), QStringLiteral("2")},
                                                                            {QStringLiteral("x"), x}, {QStringLiteral("y"), y},
                                                                            {QStringLiteral("width"), width}, {QStringLiteral("height"), 100.0}}}});
        extra.insert(QStringLiteral("m_Slots"), slotRefs);
        extra.insert(QStringLiteral("synonyms"), QJsonArray());
        extra.insert(QStringLiteral("m_Precision"), 0);
        extra.insert(QStringLiteral("m_PreviewExpanded"), false);
        extra.insert(QStringLiteral("m_PreviewMode"), 0);
        extra.insert(QStringLiteral("m_CustomColors"), QJsonObject{{QStringLiteral("m_SerializableColors"), QJsonArray()}});
        objects.append(extra);
        nodes.append(id);
    }

    /// A Property node reading `property`.
    void propertyNode(const QString &id, const QString &property, const QString &slotType, double x, double y, const QString &group = {})
    {
        const QString out = slot(id, slotType, 0, QStringLiteral("Out"), true);
        node(id, QStringLiteral("PropertyNode"), QStringLiteral("Property"), x, y, 150, {out}, group,
             QJsonObject{{QStringLiteral("m_Property"), ref(property)}});
    }

    /// A block of the master stack.
    void block(const QString &id, const QString &descriptor, const QString &slotType, const QString &name, QJsonObject value)
    {
        const QString in = slot(id, slotType, 0, name, false, value);
        node(id, QStringLiteral("BlockNode"), descriptor, 0, 0, 0, {in}, {},
             QJsonObject{{QStringLiteral("m_SerializedDescriptor"), descriptor}});
    }

    /// A property of the blackboard.
    void property(const QString &id, const QString &type, const QString &name, const QString &reference, const QJsonValue &value)
    {
        objects.append(QJsonObject{{QStringLiteral("m_SGVersion"), 1},
                                   {QStringLiteral("m_Type"), QStringLiteral("UnityEditor.ShaderGraph.Internal.") + type},
                                   {QStringLiteral("m_ObjectId"), id},
                                   {QStringLiteral("m_Guid"), QJsonObject{{QStringLiteral("m_GuidSerialized"), id + QStringLiteral("-guid")}}},
                                   {QStringLiteral("m_Name"), name},
                                   {QStringLiteral("m_DefaultReferenceName"), reference},
                                   {QStringLiteral("m_OverrideReferenceName"), QString()},
                                   {QStringLiteral("m_GeneratePropertyBlock"), true},
                                   {QStringLiteral("m_Precision"), 0},
                                   {QStringLiteral("m_Hidden"), false},
                                   {QStringLiteral("m_Value"), value}});
    }
};

/// An edge from `from`'s port to `to`'s port.
QJsonObject edge(const QString &from, int fromPort, const QString &to, int toPort)
{
    return QJsonObject{
        {QStringLiteral("m_OutputSlot"), QJsonObject{{QStringLiteral("m_Node"), Writer::ref(from)}, {QStringLiteral("m_SlotId"), fromPort}}},
        {QStringLiteral("m_InputSlot"), QJsonObject{{QStringLiteral("m_Node"), Writer::ref(to)}, {QStringLiteral("m_SlotId"), toPort}}},
    };
}

} // namespace

QByteArray demoShaderGraph(bool changed)
{
    Writer w;
    const QString waves = QStringLiteral("group-waves");
    const QString colour = QStringLiteral("group-colour");
    const QString none;

    w.property(QStringLiteral("prop-deep"), QStringLiteral("ColorShaderProperty"), QStringLiteral("Deep Colour"), QStringLiteral("_DeepColour"),
               Writer::rgba(0.04, 0.18, 0.34, 1));
    w.property(QStringLiteral("prop-shallow"), QStringLiteral("ColorShaderProperty"), QStringLiteral("Shallow Colour"), QStringLiteral("_ShallowColour"),
               Writer::rgba(0.22, 0.72, 0.78, 1));
    w.property(QStringLiteral("prop-speed"), QStringLiteral("Vector1ShaderProperty"), QStringLiteral("Wave Speed"), QStringLiteral("_WaveSpeed"),
               changed ? 0.8 : 0.5);
    w.property(QStringLiteral("prop-normal"), QStringLiteral("Texture2DShaderProperty"), QStringLiteral("Wave Normals"), QStringLiteral("_WaveNormals"),
               QJsonObject{{QStringLiteral("m_SerializedTexture"), QStringLiteral("{\"texture\":{\"instanceID\":0}}")}, {QStringLiteral("m_Guid"), QString()}});

    w.propertyNode(QStringLiteral("node-deep"), QStringLiteral("prop-deep"), QStringLiteral("Vector4MaterialSlot"), -820, -330, colour);
    w.propertyNode(QStringLiteral("node-shallow"), QStringLiteral("prop-shallow"), QStringLiteral("Vector4MaterialSlot"), -820, -260, colour);
    {
        const QString id = QStringLiteral("node-fresnel");
        w.node(id, QStringLiteral("FresnelNode"), QStringLiteral("Fresnel Effect"), -820, -170, 170,
               {w.slot(id, QStringLiteral("NormalMaterialSlot"), 0, QStringLiteral("Normal"), false, {{QStringLiteral("m_Space"), 2}}),
                w.slot(id, QStringLiteral("ViewDirectionMaterialSlot"), 1, QStringLiteral("View Dir"), false, {{QStringLiteral("m_Space"), 2}}),
                w.slot(id, QStringLiteral("Vector1MaterialSlot"), 2, QStringLiteral("Power"), false, {{QStringLiteral("m_Value"), changed ? 3.0 : 5.0}}),
                w.slot(id, QStringLiteral("Vector1MaterialSlot"), 3, QStringLiteral("Out"), true, {{QStringLiteral("m_Value"), 0.0}})},
               colour);
    }
    {
        const QString id = QStringLiteral("node-lerp");
        w.node(id, QStringLiteral("LerpNode"), QStringLiteral("Lerp"), -520, -280, 130,
               {w.slot(id, QStringLiteral("DynamicVectorMaterialSlot"), 0, QStringLiteral("A"), false, {{QStringLiteral("m_Value"), Writer::vec({0, 0, 0, 0})}}),
                w.slot(id, QStringLiteral("DynamicVectorMaterialSlot"), 1, QStringLiteral("B"), false, {{QStringLiteral("m_Value"), Writer::vec({1, 1, 1, 1})}}),
                w.slot(id, QStringLiteral("DynamicVectorMaterialSlot"), 2, QStringLiteral("T"), false, {{QStringLiteral("m_Value"), Writer::vec({0, 0, 0, 0})}}),
                w.slot(id, QStringLiteral("DynamicVectorMaterialSlot"), 3, QStringLiteral("Out"), true, {{QStringLiteral("m_Value"), Writer::vec({0, 0, 0, 0})}})},
               colour);
    }
    if (changed) {
        const QString id = QStringLiteral("node-saturate");
        w.node(id, QStringLiteral("SaturateNode"), QStringLiteral("Saturate"), -300, -250, 130,
               {w.slot(id, QStringLiteral("DynamicVectorMaterialSlot"), 0, QStringLiteral("In"), false, {{QStringLiteral("m_Value"), Writer::vec({0, 0, 0, 0})}}),
                w.slot(id, QStringLiteral("DynamicVectorMaterialSlot"), 1, QStringLiteral("Out"), true, {{QStringLiteral("m_Value"), Writer::vec({0, 0, 0, 0})}})});
    }
    {
        const QString id = QStringLiteral("node-time");
        w.node(id, QStringLiteral("TimeNode"), QStringLiteral("Time"), -1180, 60, 130,
               {w.slot(id, QStringLiteral("Vector1MaterialSlot"), 0, QStringLiteral("Time"), true, {{QStringLiteral("m_Value"), 0.0}}),
                w.slot(id, QStringLiteral("Vector1MaterialSlot"), 1, QStringLiteral("Sine Time"), true, {{QStringLiteral("m_Value"), 0.0}}),
                w.slot(id, QStringLiteral("Vector1MaterialSlot"), 2, QStringLiteral("Cosine Time"), true, {{QStringLiteral("m_Value"), 0.0}}),
                w.slot(id, QStringLiteral("Vector1MaterialSlot"), 3, QStringLiteral("Delta Time"), true, {{QStringLiteral("m_Value"), 0.0}})},
               waves);
    }
    w.propertyNode(QStringLiteral("node-speed"), QStringLiteral("prop-speed"), QStringLiteral("Vector1MaterialSlot"), -1180, 230, waves);
    {
        const QString id = QStringLiteral("node-multiply");
        w.node(id, QStringLiteral("MultiplyNode"), QStringLiteral("Multiply"), changed ? -960 : -980, changed ? 170 : 120, 130,
               {w.slot(id, QStringLiteral("DynamicValueMaterialSlot"), 0, QStringLiteral("A"), false, {{QStringLiteral("m_Value"), Writer::vec({0, 0, 0, 0})}}),
                w.slot(id, QStringLiteral("DynamicValueMaterialSlot"), 1, QStringLiteral("B"), false, {{QStringLiteral("m_Value"), Writer::vec({2, 2, 2, 2})}}),
                w.slot(id, QStringLiteral("DynamicValueMaterialSlot"), 2, QStringLiteral("Out"), true, {{QStringLiteral("m_Value"), Writer::vec({0, 0, 0, 0})}})},
               waves);
    }
    {
        const QString id = QStringLiteral("node-tiling");
        w.node(id, QStringLiteral("TilingAndOffsetNode"), QStringLiteral("Tiling And Offset"), -760, 80, 160,
               {w.slot(id, QStringLiteral("UVMaterialSlot"), 0, QStringLiteral("UV"), false, {{QStringLiteral("m_Channel"), 0}}),
                w.slot(id, QStringLiteral("Vector2MaterialSlot"), 1, QStringLiteral("Tiling"), false, {{QStringLiteral("m_Value"), Writer::vec({4, 4})}}),
                w.slot(id, QStringLiteral("Vector2MaterialSlot"), 2, QStringLiteral("Offset"), false, {{QStringLiteral("m_Value"), Writer::vec({0, 0})}}),
                w.slot(id, QStringLiteral("Vector2MaterialSlot"), 3, QStringLiteral("Out"), true, {{QStringLiteral("m_Value"), Writer::vec({0, 0})}})},
               waves);
    }
    w.propertyNode(QStringLiteral("node-normal"), QStringLiteral("prop-normal"), QStringLiteral("Texture2DMaterialSlot"), -760, 250, waves);
    {
        const QString id = QStringLiteral("node-sample");
        const QJsonObject noTexture{{QStringLiteral("m_SerializedTexture"), QStringLiteral("{\"texture\":{\"instanceID\":0}}")}, {QStringLiteral("m_Guid"), QString()}};
        w.node(id, QStringLiteral("SampleTexture2DNode"), QStringLiteral("Sample Texture 2D"), -520, 100, 180,
               {w.slot(id, QStringLiteral("Vector4MaterialSlot"), 0, QStringLiteral("RGBA"), true, {{QStringLiteral("m_Value"), Writer::vec({0, 0, 0, 0})}}),
                w.slot(id, QStringLiteral("Vector1MaterialSlot"), 4, QStringLiteral("R"), true, {{QStringLiteral("m_Value"), 0.0}}),
                w.slot(id, QStringLiteral("Vector1MaterialSlot"), 5, QStringLiteral("G"), true, {{QStringLiteral("m_Value"), 0.0}}),
                w.slot(id, QStringLiteral("Vector1MaterialSlot"), 6, QStringLiteral("B"), true, {{QStringLiteral("m_Value"), 0.0}}),
                w.slot(id, QStringLiteral("Vector1MaterialSlot"), 7, QStringLiteral("A"), true, {{QStringLiteral("m_Value"), 0.0}}),
                w.slot(id, QStringLiteral("Texture2DInputMaterialSlot"), 1, QStringLiteral("Texture"), false, {{QStringLiteral("m_Texture"), noTexture}}),
                w.slot(id, QStringLiteral("UVMaterialSlot"), 2, QStringLiteral("UV"), false, {{QStringLiteral("m_Channel"), 0}}),
                w.slot(id, QStringLiteral("SamplerStateMaterialSlot"), 3, QStringLiteral("Sampler"), false)},
               waves, QJsonObject{{QStringLiteral("m_TextureType"), 1}, {QStringLiteral("m_NormalMapSpace"), 0}});
    }
    if (!changed) {
        const QString id = QStringLiteral("node-unused");
        w.node(id, QStringLiteral("Vector1Node"), QStringLiteral("Float"), -520, 420, 130,
               {w.slot(id, QStringLiteral("Vector1MaterialSlot"), 1, QStringLiteral("X"), false, {{QStringLiteral("m_Value"), 0.25}}),
                w.slot(id, QStringLiteral("Vector1MaterialSlot"), 0, QStringLiteral("Out"), true, {{QStringLiteral("m_Value"), 0.0}})},
               none, QJsonObject{{QStringLiteral("m_Value"), 0.25}});
    }

    w.block(QStringLiteral("block-position"), QStringLiteral("VertexDescription.Position"), QStringLiteral("PositionMaterialSlot"),
            QStringLiteral("Position"), {{QStringLiteral("m_Space"), 0}});
    w.block(QStringLiteral("block-vnormal"), QStringLiteral("VertexDescription.Normal"), QStringLiteral("NormalMaterialSlot"),
            QStringLiteral("Normal"), {{QStringLiteral("m_Space"), 0}});
    w.block(QStringLiteral("block-tangent"), QStringLiteral("VertexDescription.Tangent"), QStringLiteral("TangentMaterialSlot"),
            QStringLiteral("Tangent"), {{QStringLiteral("m_Space"), 0}});
    w.block(QStringLiteral("block-color"), QStringLiteral("SurfaceDescription.BaseColor"), QStringLiteral("ColorRGBMaterialSlot"),
            QStringLiteral("Base Color"), {{QStringLiteral("m_Value"), Writer::vec({0.5, 0.5, 0.5})}, {QStringLiteral("m_ColorMode"), 0}});
    w.block(QStringLiteral("block-normal"), QStringLiteral("SurfaceDescription.NormalTS"), QStringLiteral("NormalMaterialSlot"),
            QStringLiteral("Normal (Tangent Space)"), {{QStringLiteral("m_Space"), 3}});
    w.block(QStringLiteral("block-metallic"), QStringLiteral("SurfaceDescription.Metallic"), QStringLiteral("Vector1MaterialSlot"),
            QStringLiteral("Metallic"), {{QStringLiteral("m_Value"), 0.0}});
    w.block(QStringLiteral("block-smoothness"), QStringLiteral("SurfaceDescription.Smoothness"), QStringLiteral("Vector1MaterialSlot"),
            QStringLiteral("Smoothness"), {{QStringLiteral("m_Value"), changed ? 0.75 : 0.9}});

    QJsonArray edges{
        edge(QStringLiteral("node-deep"), 0, QStringLiteral("node-lerp"), 0),
        edge(QStringLiteral("node-shallow"), 0, QStringLiteral("node-lerp"), 1),
        edge(QStringLiteral("node-fresnel"), 3, QStringLiteral("node-lerp"), 2),
        edge(QStringLiteral("node-time"), 0, QStringLiteral("node-multiply"), 0),
        edge(QStringLiteral("node-speed"), 0, QStringLiteral("node-multiply"), 1),
        edge(QStringLiteral("node-multiply"), 2, QStringLiteral("node-tiling"), 2),
        edge(QStringLiteral("node-tiling"), 3, QStringLiteral("node-sample"), 2),
        edge(QStringLiteral("node-normal"), 0, QStringLiteral("node-sample"), 1),
        edge(QStringLiteral("node-sample"), 0, QStringLiteral("block-normal"), 0),
    };
    if (changed) {
        edges.append(edge(QStringLiteral("node-lerp"), 3, QStringLiteral("node-saturate"), 0));
        edges.append(edge(QStringLiteral("node-saturate"), 1, QStringLiteral("block-color"), 0));
    } else {
        edges.append(edge(QStringLiteral("node-lerp"), 3, QStringLiteral("block-color"), 0));
    }

    w.objects.append(QJsonObject{{QStringLiteral("m_SGVersion"), 0},
                                 {QStringLiteral("m_Type"), QStringLiteral("UnityEditor.ShaderGraph.GroupData")},
                                 {QStringLiteral("m_ObjectId"), waves},
                                 {QStringLiteral("m_Title"), QStringLiteral("Waves")},
                                 {QStringLiteral("m_Position"), QJsonObject{{QStringLiteral("x"), -1200.0}, {QStringLiteral("y"), 20.0}}}});
    w.objects.append(QJsonObject{{QStringLiteral("m_SGVersion"), 0},
                                 {QStringLiteral("m_Type"), QStringLiteral("UnityEditor.ShaderGraph.GroupData")},
                                 {QStringLiteral("m_ObjectId"), colour},
                                 {QStringLiteral("m_Title"), QStringLiteral("Water colour")},
                                 {QStringLiteral("m_Position"), QJsonObject{{QStringLiteral("x"), -840.0}, {QStringLiteral("y"), -370.0}}}});
    w.objects.append(QJsonObject{
        {QStringLiteral("m_SGVersion"), 0},
        {QStringLiteral("m_Type"), QStringLiteral("UnityEditor.ShaderGraph.StickyNoteData")},
        {QStringLiteral("m_ObjectId"), QStringLiteral("note-speed")},
        {QStringLiteral("m_Title"), QStringLiteral("Wave speed")},
        {QStringLiteral("m_Content"), changed ? QStringLiteral("0.8 reads better in the harbour scene. Calmer seas: 0.3.")
                                              : QStringLiteral("Try 0.5 for the open sea.")},
        {QStringLiteral("m_TextSize"), 0},
        {QStringLiteral("m_Theme"), 0},
        {QStringLiteral("m_Position"), QJsonObject{{QStringLiteral("x"), -1180.0}, {QStringLiteral("y"), 400.0},
                                                   {QStringLiteral("width"), 230.0}, {QStringLiteral("height"), 110.0}}},
        {QStringLiteral("m_Group"), Writer::ref(QString())}});
    w.objects.append(QJsonObject{{QStringLiteral("m_SGVersion"), 0},
                                 {QStringLiteral("m_Type"), QStringLiteral("UnityEditor.Rendering.Universal.ShaderGraph.UniversalTarget")},
                                 {QStringLiteral("m_ObjectId"), QStringLiteral("target-urp")},
                                 {QStringLiteral("m_ActiveSubTarget"), Writer::ref(QStringLiteral("target-lit"))},
                                 {QStringLiteral("m_SurfaceType"), 0},
                                 {QStringLiteral("m_AlphaClip"), false},
                                 {QStringLiteral("m_TwoSided"), false}});
    w.objects.append(QJsonObject{{QStringLiteral("m_SGVersion"), 0},
                                 {QStringLiteral("m_Type"), QStringLiteral("UnityEditor.Rendering.Universal.ShaderGraph.UniversalLitSubTarget")},
                                 {QStringLiteral("m_ObjectId"), QStringLiteral("target-lit")},
                                 {QStringLiteral("m_WorkflowMode"), 1}});

    QJsonArray nodeRefs;
    for (const QString &id : w.nodes)
        nodeRefs.append(Writer::ref(id));
    const auto refs = [](const QStringList &ids) {
        QJsonArray list;
        for (const QString &id : ids)
            list.append(Writer::ref(id));
        return list;
    };
    const QJsonObject root{
        {QStringLiteral("m_SGVersion"), 3},
        {QStringLiteral("m_Type"), QStringLiteral("UnityEditor.ShaderGraph.GraphData")},
        {QStringLiteral("m_ObjectId"), QStringLiteral("graph")},
        {QStringLiteral("m_Properties"), refs({QStringLiteral("prop-deep"), QStringLiteral("prop-shallow"), QStringLiteral("prop-speed"),
                                               QStringLiteral("prop-normal")})},
        {QStringLiteral("m_Keywords"), QJsonArray()},
        {QStringLiteral("m_Dropdowns"), QJsonArray()},
        {QStringLiteral("m_Nodes"), nodeRefs},
        {QStringLiteral("m_GroupDatas"), refs({waves, colour})},
        {QStringLiteral("m_StickyNoteDatas"), refs({QStringLiteral("note-speed")})},
        {QStringLiteral("m_Edges"), edges},
        {QStringLiteral("m_VertexContext"),
         QJsonObject{{QStringLiteral("m_Position"), QJsonObject{{QStringLiteral("x"), 0.0}, {QStringLiteral("y"), -360.0}}},
                     {QStringLiteral("m_Blocks"), refs({QStringLiteral("block-position"), QStringLiteral("block-vnormal"), QStringLiteral("block-tangent")})}}},
        {QStringLiteral("m_FragmentContext"),
         QJsonObject{{QStringLiteral("m_Position"), QJsonObject{{QStringLiteral("x"), 0.0}, {QStringLiteral("y"), -160.0}}},
                     {QStringLiteral("m_Blocks"), refs({QStringLiteral("block-color"), QStringLiteral("block-normal"), QStringLiteral("block-metallic"),
                                                        QStringLiteral("block-smoothness")})}}},
        {QStringLiteral("m_Path"), QStringLiteral("Shader Graphs")},
        {QStringLiteral("m_OutputNode"), Writer::ref(QString())},
        {QStringLiteral("m_ActiveTargets"), refs({QStringLiteral("target-urp")})},
    };

    QByteArray text = QJsonDocument(root).toJson(QJsonDocument::Indented) + "\n";
    for (const QJsonObject &object : std::as_const(w.objects))
        text += QJsonDocument(object).toJson(QJsonDocument::Indented) + "\n";
    return text;
}

namespace {

/// One entry the way Shader Graph before 10 wrote it: the class name beside the object, and the
/// object itself as a string of JSON.
QJsonObject wrapped(const QString &type, const QJsonObject &data)
{
    return QJsonObject{{QStringLiteral("typeInfo"), QJsonObject{{QStringLiteral("fullName"), type}}},
                       {QStringLiteral("JSONnodeData"), QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Indented))}};
}

/// A slot of a graph from before Shader Graph 10.
QJsonObject legacySlot(const QString &type, int id, const QString &name, bool output, const QJsonValue &value = {})
{
    QJsonObject data{{QStringLiteral("m_Id"), id},
                     {QStringLiteral("m_DisplayName"), name},
                     {QStringLiteral("m_SlotType"), output ? 1 : 0},
                     {QStringLiteral("m_Priority"), 2147483647},
                     {QStringLiteral("m_Hidden"), false},
                     {QStringLiteral("m_ShaderOutputName"), name}};
    if (!value.isUndefined())
        data.insert(QStringLiteral("m_Value"), value);
    return wrapped(QStringLiteral("UnityEditor.ShaderGraph.") + type, data);
}

/// A node of a graph from before Shader Graph 10 at `x`, `y`.
QJsonObject legacyNode(const QString &guid, const QString &type, const QString &name, double x, double y, const QJsonArray &ports,
                       const QJsonObject &more = {}, const QString &group = QStringLiteral("00000000000000000000000000000000"))
{
    QJsonObject data{
        {QStringLiteral("m_GuidSerialized"), guid},
        {QStringLiteral("m_GroupGuidSerialized"), group},
        {QStringLiteral("m_Name"), name},
        {QStringLiteral("m_NodeVersion"), 0},
        {QStringLiteral("m_DrawState"),
         QJsonObject{{QStringLiteral("m_Expanded"), true},
                     {QStringLiteral("m_Position"), QJsonObject{{QStringLiteral("serializedVersion"), QStringLiteral("2")},
                                                                {QStringLiteral("x"), x}, {QStringLiteral("y"), y},
                                                                {QStringLiteral("width"), 130.0}, {QStringLiteral("height"), 100.0}}}}},
        {QStringLiteral("m_SerializableSlots"), ports},
        {QStringLiteral("m_Precision"), 0},
        {QStringLiteral("m_PreviewExpanded"), true},
        {QStringLiteral("m_CustomColors"), QJsonObject{{QStringLiteral("m_SerializableColors"), QJsonArray()}}},
    };
    for (auto it = more.begin(); it != more.end(); ++it)
        data.insert(it.key(), it.value());
    return wrapped(QStringLiteral("UnityEditor.ShaderGraph.") + type, data);
}

/// An edge of a graph from before Shader Graph 10.
QJsonObject legacyEdge(const QString &from, int fromPort, const QString &to, int toPort)
{
    return wrapped(QStringLiteral("UnityEditor.Graphing.Edge"),
                   QJsonObject{{QStringLiteral("m_OutputSlot"), QJsonObject{{QStringLiteral("m_SlotId"), fromPort}, {QStringLiteral("m_NodeGUIDSerialized"), from}}},
                               {QStringLiteral("m_InputSlot"), QJsonObject{{QStringLiteral("m_SlotId"), toPort}, {QStringLiteral("m_NodeGUIDSerialized"), to}}}});
}

/// A vector value {x, y, z, w}.
QJsonObject legacyVector(double x, double y, double z, double w)
{
    return QJsonObject{{QStringLiteral("x"), x}, {QStringLiteral("y"), y}, {QStringLiteral("z"), z}, {QStringLiteral("w"), w}};
}

} // namespace

QByteArray legacyShaderGraph(double multiplyB, bool twoSided)
{
    const QString tint = QStringLiteral("4f6e0a1b2c3d4e5f60718293a4b5c6d7");
    const QString group = QStringLiteral("9a8b7c6d5e4f30211203f4e5d6c7b8a9");
    const QJsonObject color{{QStringLiteral("x"), 0.5}, {QStringLiteral("y"), 0.5}, {QStringLiteral("z"), 0.5}};
    const QJsonObject root{
        {QStringLiteral("m_SerializedProperties"),
         QJsonArray{wrapped(QStringLiteral("UnityEditor.ShaderGraph.Internal.ColorShaderProperty"),
                            QJsonObject{{QStringLiteral("m_Guid"), QJsonObject{{QStringLiteral("m_GuidSerialized"), tint}}},
                                        {QStringLiteral("m_Name"), QStringLiteral("Tint")},
                                        {QStringLiteral("m_DefaultReferenceName"), QStringLiteral("Color_A1B2C3")},
                                        {QStringLiteral("m_OverrideReferenceName"), QStringLiteral("_Tint")},
                                        {QStringLiteral("m_Value"), QJsonObject{{QStringLiteral("r"), 1.0}, {QStringLiteral("g"), 0.5},
                                                                                {QStringLiteral("b"), 0.0}, {QStringLiteral("a"), 1.0}}},
                                        {QStringLiteral("m_ColorMode"), 0}})}},
        {QStringLiteral("m_SerializedKeywords"), QJsonArray()},
        {QStringLiteral("m_SerializableNodes"),
         QJsonArray{
             legacyNode(QStringLiteral("master"), QStringLiteral("PBRMasterNode"), QStringLiteral("PBR Master"), 0, 0,
                        QJsonArray{legacySlot(QStringLiteral("PositionMaterialSlot"), 9, QStringLiteral("Vertex Position"), false),
                                   legacySlot(QStringLiteral("ColorRGBMaterialSlot"), 0, QStringLiteral("Albedo"), false, color),
                                   legacySlot(QStringLiteral("Vector1MaterialSlot"), 2, QStringLiteral("Metallic"), false, 0.0)},
                        QJsonObject{{QStringLiteral("m_SerializableSubShaders"),
                                     QJsonArray{wrapped(QStringLiteral("UnityEditor.Rendering.Universal.UniversalPBRSubShader"), {})}},
                                    {QStringLiteral("m_SurfaceType"), 0},
                                    {QStringLiteral("m_Model"), 1},
                                    {QStringLiteral("m_TwoSided"), twoSided}}),
             legacyNode(QStringLiteral("multiply"), QStringLiteral("MultiplyNode"), QStringLiteral("Multiply"), -400, 0,
                        QJsonArray{legacySlot(QStringLiteral("DynamicValueMaterialSlot"), 0, QStringLiteral("A"), false, legacyVector(0, 0, 0, 0)),
                                   legacySlot(QStringLiteral("DynamicValueMaterialSlot"), 1, QStringLiteral("B"), false, legacyVector(multiplyB, 2, 2, 2)),
                                   legacySlot(QStringLiteral("DynamicValueMaterialSlot"), 2, QStringLiteral("Out"), true, legacyVector(0, 0, 0, 0))},
                        {}, group),
             legacyNode(QStringLiteral("prop-node"), QStringLiteral("PropertyNode"), QStringLiteral("Property"), -700, 0,
                        QJsonArray{legacySlot(QStringLiteral("Vector4MaterialSlot"), 0, QStringLiteral("Tint"), true, legacyVector(0, 0, 0, 0))},
                        QJsonObject{{QStringLiteral("m_PropertyGuidSerialized"), tint}}, group),
         }},
        {QStringLiteral("m_Groups"),
         QJsonArray{QJsonObject{{QStringLiteral("m_GuidSerialized"), group},
                                {QStringLiteral("m_Title"), QStringLiteral("Tinting")},
                                {QStringLiteral("m_Position"), QJsonObject{{QStringLiteral("x"), -720.0}, {QStringLiteral("y"), -40.0}}}}}},
        {QStringLiteral("m_StickyNotes"),
         QJsonArray{QJsonObject{{QStringLiteral("m_GuidSerialized"), QStringLiteral("5d4c3b2a19f8e7d6c5b4a39281706f5e")},
                                {QStringLiteral("m_GroupGuidSerialized"), QStringLiteral("00000000000000000000000000000000")},
                                {QStringLiteral("m_Title"), QStringLiteral("Remember")},
                                {QStringLiteral("m_Content"), QStringLiteral("Keep the tint subtle")},
                                {QStringLiteral("m_TextSize"), 0},
                                {QStringLiteral("m_Theme"), 0},
                                {QStringLiteral("m_Position"), QJsonObject{{QStringLiteral("serializedVersion"), QStringLiteral("2")},
                                                                           {QStringLiteral("x"), -700.0}, {QStringLiteral("y"), 300.0},
                                                                           {QStringLiteral("width"), 200.0}, {QStringLiteral("height"), 160.0}}}}}},
        {QStringLiteral("m_SerializableEdges"),
         QJsonArray{legacyEdge(QStringLiteral("prop-node"), 0, QStringLiteral("multiply"), 0),
                    legacyEdge(QStringLiteral("multiply"), 2, QStringLiteral("master"), 0),
                    legacyEdge(QStringLiteral("gone"), 0, QStringLiteral("master"), 2)}},
        {QStringLiteral("m_PreviewData"), QJsonObject{{QStringLiteral("serializedMesh"), QJsonObject{}}}},
        {QStringLiteral("m_Path"), QStringLiteral("Shader Graphs")},
        {QStringLiteral("m_ConcretePrecision"), 0},
        {QStringLiteral("m_ActiveOutputNodeGuidSerialized"), QStringLiteral("master")},
    };
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}


} // namespace gitease::test
