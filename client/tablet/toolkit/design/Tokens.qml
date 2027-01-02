pragma Singleton
import QtQuick

// Ink.Design tokens. Sizes are in dp; dp() converts to device px.
QtObject {
    // Device px per dp; the host binds it to the short side / 900.
    property real scale: 1
    // Maps each colour to ink or grey for monochrome panels.
    property bool monochrome: false

    readonly property color paper: "#ffffff"
    readonly property color ink: "#000000"
    readonly property color ink2: "#4a4a4a"
    readonly property color ink3: "#6b6b6b"
    readonly property color rule: "#c4c4c4"
    readonly property color wash: "#ebebeb"
    readonly property color accent: monochrome ? ink : "#2b4fd6"
    // Text an edit removes and adds.
    readonly property color removed: monochrome ? ink3 : "#cf222e"
    readonly property color added: monochrome ? ink : "#00571b"
    readonly property color scrim: "#b3ffffff"

    readonly property real hairline: Math.max(1, Math.round(scale))
    readonly property real space4: dp(4)
    readonly property real space8: dp(8)
    readonly property real space12: dp(12)
    readonly property real space16: dp(16)
    readonly property real space24: dp(24)
    readonly property real space32: dp(32)
    readonly property real target: dp(40)
    readonly property real iconSize: dp(20)
    readonly property real stroke: dp(1.5)

    // Page workarea: rail, header, page inset and side panels.
    readonly property real railWidth: dp(56)
    readonly property real headerHeight: dp(56)
    readonly property real pagePad: dp(40)
    readonly property real portraitTreeWidth: dp(260)
    readonly property real landscapeTreeWidth: dp(300)
    readonly property real contextOverlayWidth: dp(380)
    readonly property real contextDockedWidth: dp(300)
    // Page text column, gutter and writing margin per column set.
    readonly property var columns: ({
        portrait: { text: dp(540), gutter: dp(32), margin: dp(232) },
        landscape: { text: dp(540), gutter: dp(32), margin: dp(240) },
        narrow: { text: dp(520), gutter: dp(32), margin: dp(220) }
    })

    readonly property var type: ({
        h1: { family: "Geist", size: 28, weight: Font.DemiBold, caps: Font.MixedCase, tracking: 0, leading: 36 },
        title: { family: "OpenMono", size: 24, weight: Font.DemiBold, caps: Font.MixedCase, tracking: 0 },
        body: { family: "OpenMono", size: 16, weight: Font.Normal, caps: Font.MixedCase, tracking: 0 },
        bodyStrong: { family: "OpenMono", size: 16, weight: Font.Medium, caps: Font.MixedCase, tracking: 0 },
        documentBody: { family: "Geist", size: 18, weight: Font.Normal, caps: Font.MixedCase, tracking: 0, leading: 27 },
        documentStrong: { family: "Geist", size: 18, weight: Font.DemiBold, caps: Font.MixedCase, tracking: 0, leading: 27 },
        nav: { family: "OpenMono", size: 15, weight: Font.Normal, caps: Font.MixedCase, tracking: 0 },
        navStrong: { family: "OpenMono", size: 15, weight: Font.Medium, caps: Font.MixedCase, tracking: 0 },
        small: { family: "OpenMono", size: 14, weight: Font.Normal, caps: Font.MixedCase, tracking: 0 },
        meta: { family: "OpenMono", size: 12, weight: Font.Normal, caps: Font.MixedCase, tracking: 0 },
        label: { family: "OpenMono", size: 11, weight: Font.Normal, caps: Font.AllUppercase, tracking: 0.08 }
    })

    function dp(value: real): real {
        return value * scale
    }

    function font(variant: string): font {
        const role = type[variant]
        const size = Math.round(dp(role.size))
        return Qt.font({
            family: role.family,
            pixelSize: size,
            weight: role.weight,
            capitalization: role.caps,
            letterSpacing: size * role.tracking
        })
    }
}
