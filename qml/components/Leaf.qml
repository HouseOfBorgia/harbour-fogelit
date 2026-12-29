import QtQuick 2.0

// The leaf silhouette of the Fogelit icon: two opposite corners fully
// rounded (top-right, bottom-left), the other two almost square.
// Draws a diagonal two-colour fill, or an Image cropped to fill the shape.
// Static: it only repaints when its size, colours or image change.
ShaderEffect {
    id: leaf

    // Fill, from the top-left corner to the bottom-right corner.
    property color colorA: "transparent"
    property color colorB: colorA
    // Radius of the rounded corners; the icon uses half the side.
    property real bigRadius: Math.min(width, height) / 2
    property real smallRadius: Math.min(width, height) * 0.04
    // Optional hairline along the edge (fill mode only).
    property color borderColor: "transparent"
    property real borderWidth: 0
    // Optional Image item (keep it visible: false). Cropped like
    // Image.PreserveAspectCrop.
    property Item image: null

    readonly property bool hasImage: image !== null
    property variant source: image
    property size pixelSize: Qt.size(width, height)
    property real bigR: Math.min(bigRadius, Math.min(width, height) / 2)
    property real smallR: Math.min(smallRadius, bigR)

    readonly property real _imgAspect: image && image.implicitHeight > 0
                                       ? image.implicitWidth / image.implicitHeight : 1
    readonly property real _boxAspect: height > 0 ? width / height : 1
    property point cropScale: _imgAspect > _boxAspect
                              ? Qt.point(_boxAspect / _imgAspect, 1)
                              : Qt.point(1, _imgAspect / _boxAspect)
    property point cropOffset: Qt.point((1 - cropScale.x) / 2, (1 - cropScale.y) / 2)

    readonly property string _maskCode: "
        varying highp vec2 qt_TexCoord0;
        uniform lowp float qt_Opacity;
        uniform highp vec2 pixelSize;
        uniform highp float bigR;
        uniform highp float smallR;
        // Signed distance to the leaf outline in pixels (negative inside).
        highp float leafDistance() {
            highp vec2 p = (qt_TexCoord0 - vec2(0.5)) * pixelSize;
            // Top-right and bottom-left quadrants get the big radius.
            highp float r = (p.x * p.y < 0.0) ? bigR : smallR;
            highp vec2 q = abs(p) - 0.5 * pixelSize + vec2(r);
            return min(max(q.x, q.y), 0.0) + length(max(q, vec2(0.0))) - r;
        }
        highp float leafMask() {
            return clamp(0.5 - leafDistance(), 0.0, 1.0);
        }
    "

    fragmentShader: hasImage ? _maskCode + "
        uniform sampler2D source;
        uniform highp vec2 cropScale;
        uniform highp vec2 cropOffset;
        void main() {
            gl_FragColor = texture2D(source, cropOffset + qt_TexCoord0 * cropScale)
                           * leafMask() * qt_Opacity;
        }
    " : _maskCode + "
        // Qt hands colour uniforms over already premultiplied.
        uniform lowp vec4 colorA;
        uniform lowp vec4 colorB;
        uniform lowp vec4 borderColor;
        uniform highp float borderWidth;
        void main() {
            highp float d = leafDistance();
            lowp vec4 c = mix(colorA, colorB, (qt_TexCoord0.x + qt_TexCoord0.y) * 0.5);
            // 1 on the hairline, 0 further inside.
            highp float edge = borderWidth > 0.0
                    ? clamp(d + borderWidth + 0.5, 0.0, 1.0) : 0.0;
            gl_FragColor = mix(c, borderColor, edge) * clamp(0.5 - d, 0.0, 1.0) * qt_Opacity;
        }
    "
}
