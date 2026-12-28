import QtQuick

Image {
    id: glyph
    property string name
    property color color: look.text
    property int size: 18
    property bool filled: false

    readonly property var shapes: ({
        back: "<path d='M15 5l-7 7 7 7'/>", next: "<path d='M9 5l7 7-7 7'/>", up: "<path d='M5 15l7-7 7 7'/>", down: "<path d='M5 9l7 7 7-7'/>",
        close: "<path d='M6 6l12 12M18 6L6 18'/>", check: "<path d='M5 13l4 4L19 7'/>", plus: "<path d='M12 5v14M5 12h14'/>",
        search: "<circle cx='11' cy='11' r='6.5'/><path d='M16 16l4.5 4.5'/>",
        note: "<path d='M6 3h8l5 5v13H6z'/><path d='M14 3v5h5M9 13h6M9 17h4'/>", newnote: "<path d='M12 4H5v16h14v-8'/><path d='M18 3l3 3-9 9H9v-3z'/>",
        folder: "<path d='M3 6h6l2 2.5h10V19H3z'/>", newfolder: "<path d='M3 6h6l2 2.5h10V19H3z'/><path d='M12 11v5M9.5 13.5h5'/>",
        gist: "<path d='M8 7l-5 5 5 5M16 7l5 5-5 5'/>", lock: "<rect x='5' y='11' width='14' height='9' rx='1'/><path d='M8 11V8a4 4 0 0 1 8 0v3'/>",
        unlock: "<rect x='5' y='11' width='14' height='9' rx='1'/><path d='M8 11V8a4 4 0 0 1 7.7-1.5'/>",
        pin: "<path d='M9 3h6l-1 7 3 3H7l3-3z'/><path d='M12 13v8'/>", bell: "<path d='M6 17V11a6 6 0 0 1 12 0v6l1.5 1.5h-15z'/><path d='M10 21h4'/>",
        copy: "<rect x='8' y='8' width='12' height='12' rx='1'/><path d='M16 8V4H4v12h4'/>", share: "<path d='M12 15V3M8 7l4-4 4 4M5 12v8h14v-8'/>",
        trash: "<path d='M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13M10 11v5M14 11v5'/>", restore: "<path d='M4 12a8 8 0 1 0 2.5-5.8L4 8.5'/><path d='M4 4v4.5h4.5'/>",
        clock: "<circle cx='12' cy='12' r='8.5'/><path d='M12 7v5l3.5 2'/>", sync: "<path d='M4 12a8 8 0 0 1 14-5l2 2M20 5v4h-4M20 12a8 8 0 0 1-14 5l-2-2M4 19v-4h4'/>",
        cloudoff: "<path d='M7 18a4 4 0 0 1-.5-8A6 6 0 0 1 18 9.5 4.3 4.3 0 0 1 17.500 18z'/><path d='M4 4l16 16'/>", alert: "<path d='M12 4l9 16H3z'/><path d='M12 10v5M12 17.500v.5'/>",
        push: "<path d='M12 20V8M7.500 12L12 7.500l4.500 4.500M5 4h14'/>", sort: "<path d='M7 5v14M4 16l3 3 3-3M17 19V5M14 8l3-3 3 3'/>",
        gear: "<circle cx='12' cy='12' r='3'/><path d='M12 3v3M12 18v3M3 12h3M18 12h3M5.600 5.600l2.200 2.200M16.200 16.200l2.200 2.200M5.600 18.400l2.200-2.200M16.200 7.800l2.200-2.200'/>",
        todo: "<rect x='4' y='4' width='16' height='16' rx='1'/><path d='M8 12l3 3 5-6'/>", today: "<rect x='4' y='5' width='16' height='15' rx='1'/><path d='M4 10h16M8 3v4M16 3v4'/>",
        more: "<circle cx='6' cy='12' r='1'/><circle cx='12' cy='12' r='1'/><circle cx='18' cy='12' r='1'/>", tag: "<path d='M4 4h8l8 8-8 8-8-8z'/><circle cx='8.500' cy='8.500' r='1'/>",
        "case": "<path d='M3 18l4.500-12L12 18M4.500 14h6'/><circle cx='17' cy='15' r='3'/><path d='M20 12v6'/>",
        square: "<rect x='4' y='4' width='16' height='16' rx='2'/>", circle: "<circle cx='12' cy='12' r='8.500'/>", diamond: "<path d='M12 3l9 9-9 9-9-9z'/>",
        shield: "<path d='M12 3l8 3v6c0 5-3.500 7.500-8 9-4.500-1.500-8-4-8-9V6z'/>", triangle: "<path d='M12 3.500l9.500 17h-19z'/>",
        star: "<path d='M12 3l2.800 5.900 6.400.8-4.700 4.500 1.200 6.400-5.700-3.100-5.700 3.100 1.200-6.400L2.800 9.700l6.400-.8z'/>", hexagon: "<path d='M7 3.500h10l5 8.500-5 8.500H7L2 12z'/>",
        heart: "<path d='M12 20.500C5 15.500 3 12.500 3 9a4.700 4.700 0 0 1 9-2 4.700 4.700 0 0 1 9 2c0 3.500-2 6.500-9 11.500z'/>"
    })

    width: size
    height: size
    sourceSize: Qt.size(size * Screen.devicePixelRatio, size * Screen.devicePixelRatio)
    source: shapes[name] ? "data:image/svg+xml;utf8," + encodeURIComponent("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='" + (filled ? color.toString().slice(-6).padStart(7, "#") : "none")
        + "' stroke='" + color.toString().slice(-6).padStart(7, "#") + "' stroke-width='1.7' stroke-linecap='round' stroke-linejoin='round'>" + shapes[name] + "</svg>") : ""
}
