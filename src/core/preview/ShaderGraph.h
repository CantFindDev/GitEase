#pragma once

#include <QHash>
#include <QList>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>
#include <utility>

namespace gitease::core {

/// What a Shader Graph port carries, which decides its colour (Unity's own port colours).
enum class ShaderValueType { Float, Vector2, Vector3, Vector4, Dynamic, Boolean, Matrix, Texture, Sampler, Gradient, Other };

/// One port of a node: an input on the left or an output on the right.
struct ShaderGraphPort {
    int id = 0;                 ///< local to its node; edges name it
    QString name;
    bool output = false;
    bool hidden = false;
    ShaderValueType type = ShaderValueType::Other;
    QList<double> value;        ///< an input's own value when nothing is connected; empty when it has none
    bool isColor = false;       ///< `value` is a colour (r, g, b[, a])
    QString binding;            ///< a mesh value Unity fills in: "position", "normal", "uv", …; empty for none
    int bindingSpace = -1;      ///< the binding's space, or its UV channel
    QString textureGuid;        ///< a texture input's chosen texture
    bool operator==(const ShaderGraphPort &) const = default;
};

/// One node on the canvas, or one block of the master stack.
struct ShaderGraphNode {
    QString id;
    QString type;               ///< Unity's class name without its namespace: "MultiplyNode"
    QString title;
    QRectF rect;                ///< where and how big Unity drew it
    QString group;              ///< the id of the group it sits in, or empty
    bool expanded = true;       ///< false: collapsed, showing only its connected ports
    QString context;            ///< "vertex" or "fragment" for a block of the master stack
    QString descriptor;         ///< a block's slot in the stack: "SurfaceDescription.BaseColor"
    QList<ShaderGraphPort> ports;
    QList<std::pair<QString, QString>> settings; ///< the node's other fields, name and value as text, by name
    QString subGraphGuid;       ///< the sub graph a SubGraphNode uses
    QString input;              ///< the property or keyword a PropertyNode or KeywordNode reads
    /// The port with `portId`, or null.
    const ShaderGraphPort *port(int portId) const;
};

/// A wire from an output port to an input port.
struct ShaderGraphEdge {
    QString fromNode;
    int fromPort = 0;
    QString toNode;
    int toPort = 0;
    /// The edge as one string, the same on both sides of a change.
    QString key() const;
    bool operator==(const ShaderGraphEdge &) const = default;
};

/// A titled frame around some nodes; its box follows them.
struct ShaderGraphGroup {
    QString id;
    QString title;
    QPointF position;           ///< where it stands while it holds nothing
};

/// A sticky note.
struct ShaderGraphNote {
    QString id;
    QString title;
    QString content;
    QRectF rect;
    QString group;
};

/// A property, keyword or dropdown from the blackboard.
struct ShaderGraphInput {
    QString id;
    QString kind;               ///< "property", "keyword" or "dropdown"
    QString name;
    QString reference;          ///< the name the shader code uses
    ShaderValueType type = ShaderValueType::Other;
    QString value;              ///< its default, as text
    QList<double> numbers;      ///< the same default as numbers, when it is numbers
    bool isColor = false;
    QString textureGuid;
};

/// One of the graph's targets (URP, HDRP, Built-in) with its kind of material and its settings.
struct ShaderGraphTarget {
    QString id;
    QString type;               ///< "UniversalTarget"
    QString subTarget;          ///< "UniversalLitSubTarget"
    QList<std::pair<QString, QString>> settings;
};

/// The Vertex or Fragment part of the master stack: where it stands and its blocks, top down.
struct ShaderGraphStack {
    QPointF position;
    QStringList blocks;         ///< node ids
};

/// A Unity Shader Graph (.shadergraph) or Sub Graph (.shadersubgraph), as read from its text.
struct ShaderGraph {
    bool ok = false;            ///< the text read as a Shader Graph
    bool legacy = false;        ///< written by Shader Graph before 10 (Unity 2020.1 or older): the master node is a node, no stack
    bool subGraph = false;
    QString masterNode;         ///< legacy: the master node the shader is made from
    QString path;               ///< where the Create menu files it ("Sub Graphs")
    QList<ShaderGraphNode> nodes;
    QList<ShaderGraphEdge> edges;
    QList<ShaderGraphGroup> groups;
    QList<ShaderGraphNote> notes;
    QList<ShaderGraphInput> inputs;
    QList<ShaderGraphTarget> targets;
    ShaderGraphStack vertex;
    ShaderGraphStack fragment;
    QHash<QString, qsizetype> nodeIndex; ///< node id -> its place in `nodes`

    /// The node with `nodeId`, or null.
    const ShaderGraphNode *node(const QString &nodeId) const;
    /// The input with `inputId`, or null.
    const ShaderGraphInput *input(const QString &inputId) const;
};

/// How a node, note, input or edge differs between two versions of a graph.
enum class ShaderGraphChange { Same, Added, Removed, Moved, Changed };

/// One thing that differs inside a node, input or target. `before` or `now` is empty when the
/// thing is new or gone.
struct ShaderGraphFieldChange {
    enum class What { Title, Port, PortAdded, PortRemoved, Setting, Name, Value, Reference };
    What what = What::Setting;
    QString name;               ///< the port or setting
    QString before;
    QString now;
};

/// What changed about one node, input, note or target.
struct ShaderGraphItemChange {
    ShaderGraphChange change = ShaderGraphChange::Same;
    bool moved = false;         ///< it also moved, besides any other change
    QList<ShaderGraphFieldChange> fields;
};

/// Everything that differs between two versions of a graph, matched by the ids Unity keeps.
struct ShaderGraphChanges {
    QHash<QString, ShaderGraphItemChange> nodes;   ///< only those not the same
    QHash<QString, ShaderGraphItemChange> inputs;
    QHash<QString, ShaderGraphItemChange> notes;
    QHash<QString, ShaderGraphItemChange> targets;
    QSet<QString> groupsRetitled;
    QSet<QString> edgesAdded;                      ///< ShaderGraphEdge::key()
    QSet<QString> edgesRemoved;
    int nodesAdded = 0;
    int nodesRemoved = 0;
    int nodesChanged = 0;
    int nodesMoved = 0;                            ///< moved and nothing else
    /// True when nothing at all differs.
    bool isEmpty() const;
};

/// Sizes for laying out a graph, in canvas units (Unity's own pixels).
struct ShaderGraphMetrics {
    qreal header = 30;          ///< a node's title bar
    qreal row = 22;             ///< one port
    qreal padding = 8;          ///< inside a node, around its rows
    qreal gap = 24;             ///< between a node's input and output names
    qreal pinInset = 9;         ///< from a node's side to the middle of its port's dot
    qreal stackWidth = 220;     ///< the master stack
    qreal stackHeader = 30;
    qreal block = 30;           ///< one block of the master stack
    qreal stackGap = 24;        ///< the least room between Vertex and Fragment
    qreal groupMargin = 16;
    qreal groupHeader = 34;
    qreal redirect = 24;        ///< a redirect node's side
};

/// Where everything of a graph is drawn.
struct ShaderGraphLayout {
    QHash<QString, QRectF> nodes;                  ///< node and block boxes
    QHash<QString, QHash<int, QPointF>> pins;      ///< node id -> port id -> the middle of its dot
    QHash<QString, QList<int>> shownPorts;         ///< node id -> the ports drawn, inputs then outputs
    QHash<QString, QRectF> groups;
    QHash<QString, QRectF> notes;
    QRectF vertex;                                 ///< the stack parts; empty in a sub graph and a legacy graph
    QRectF fragment;
    QRectF bounds;                                 ///< everything
};

/// Reading, comparing and laying out Unity Shader Graphs. All pure.
class ShaderGraphs {
public:
    /// Whether `path` is a Shader Graph or a Sub Graph (".shadergraph", ".shadersubgraph").
    static bool isShaderGraphPath(const QString &path);
    /// The graph written in `text`; `ok` is false when it isn't one.
    static ShaderGraph parse(const QByteArray &text);
    /// What differs from `before` to `now`.
    static ShaderGraphChanges compare(const ShaderGraph &before, const ShaderGraph &now);
    /// `now` with what `before` had and `now` lost put back where it was, for drawing the changes.
    static ShaderGraph combined(const ShaderGraph &before, const ShaderGraph &now);
    /// Where each node, port, group and note of `graph` goes; `textWidth` measures a title or a
    /// port's name in the font it will be drawn in.
    static ShaderGraphLayout layOut(const ShaderGraph &graph, const ShaderGraphMetrics &metrics,
                                    const std::function<qreal(const QString &)> &textWidth);
    /// Numbers as a port shows them: "0.5", or "1, 0, 0.25".
    static QString numbersText(const QList<double> &numbers);
    /// "SurfaceDescription.BaseColor" or "m_FunctionName" as words: "Base Color", "Function Name".
    static QString wordsOf(const QString &name);
};

} // namespace gitease::core
