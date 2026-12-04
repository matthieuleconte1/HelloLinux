import QtQuick
import Hello
import Hello.Core

Item {
    id: root

    property string text: ""
    property bool plain: false
    property bool monospace: false

    signal linkActivated(string url)
    signal copyRequested(string text)

    function plainText() {
        return blocksModel.plainText()
    }

    implicitHeight: column.implicitHeight

    MarkdownBlocksModel {
        id: blocksModel
        text: root.text
        plain: root.plain
        monospace: root.monospace
    }

    FontMetrics {
        id: bodyMetrics
        font.family: Theme.fontFamily
        font.pixelSize: Theme.proseFontSize
    }

    Column {
        id: column
        width: root.width
        spacing: 6

        Repeater {
            model: blocksModel

            delegate: Item {
                id: blockHost

                required property string kind
                required property string blockText
                required property int level
                required property int indent
                required property string marker
                required property bool done
                required property string language
                required property bool monospace
                required property var tableHeader
                required property var tableAlign
                required property var tableRows

                width: column.width
                implicitHeight: loader.item ? loader.item.implicitHeight : 0
                height: implicitHeight

                Loader {
                    id: loader
                    readonly property Item block: blockHost
                    width: parent.width
                    sourceComponent: {
                        switch (blockHost.kind) {
                        case "heading": return headingComp
                        case "bullet": return bulletComp
                        case "task": return taskComp
                        case "quote": return quoteComp
                        case "code": return codeComp
                        case "math": return mathComp
                        case "table": return tableComp
                        case "rule": return ruleComp
                        case "plain": return plainComp
                        default: return paragraphComp
                        }
                    }
                }
            }
        }
    }

    Component {
        id: headingComp
        Item {
            readonly property var blk: parent ? parent.block : null
            implicitHeight: headingText.implicitHeight + 4
            RichTextItem {
                id: headingText
                y: 4
                width: parent.width
                height: implicitHeight
                cache: LatexCache
                text: parent.blk ? parent.blk.blockText : ""
                fontFamily: Theme.fontFamily
                monoFamily: Theme.fontMono
                pixelSize: parent.blk && parent.blk.level === 1 ? Theme.titleFontSize
                           : parent.blk && parent.blk.level === 2 ? Theme.subtitleFontSize : Theme.rowFontSize
                color: Theme.text
                linkColor: Theme.accent
                bold: true
                onLinkActivated: url => root.linkActivated(url)
                onCopyRequested: latex => root.copyRequested(latex)
            }
        }
    }

    Component {
        id: paragraphComp
        RichTextItem {
            readonly property var blk: parent ? parent.block : null
            width: parent ? parent.width : 0
            height: implicitHeight
            cache: LatexCache
            text: blk ? blk.blockText : ""
            fontFamily: Theme.fontFamily
            monoFamily: Theme.fontMono
            pixelSize: Theme.proseFontSize
            color: Theme.text
            linkColor: Theme.accent
            onLinkActivated: url => root.linkActivated(url)
            onCopyRequested: latex => root.copyRequested(latex)
        }
    }

    Component {
        id: bulletComp
        Item {
            readonly property var blk: parent ? parent.block : null
            readonly property real indentPx: blk ? blk.indent * 16 : 0
            implicitHeight: Math.max(bulletText.implicitHeight, markText.y + markText.implicitHeight)

            Text {
                id: markText
                x: parent.indentPx
                y: Math.max(0, bulletText.firstBaseline - bodyMetrics.ascent)
                text: parent.blk ? parent.blk.marker : ""
                color: Theme.textDim
                font.family: Theme.fontFamily
                font.pixelSize: Theme.proseFontSize
            }

            RichTextItem {
                id: bulletText
                x: markText.x + markText.implicitWidth + 8
                width: Math.max(parent.width - x, 1)
                height: implicitHeight
                cache: LatexCache
                text: parent.blk ? parent.blk.blockText : ""
                fontFamily: Theme.fontFamily
                monoFamily: Theme.fontMono
                pixelSize: Theme.proseFontSize
                color: Theme.text
                linkColor: Theme.accent
                onLinkActivated: url => root.linkActivated(url)
                onCopyRequested: latex => root.copyRequested(latex)
            }
        }
    }

    Component {
        id: taskComp
        Item {
            readonly property var blk: parent ? parent.block : null
            readonly property real indentPx: blk ? blk.indent * 16 : 0
            readonly property bool isDone: blk ? blk.done : false
            implicitHeight: Math.max(taskText.implicitHeight, checkText.y + checkText.implicitHeight)

            Text {
                id: checkText
                x: parent.indentPx
                y: Math.max(0, taskText.firstBaseline - bodyMetrics.ascent)
                text: parent.isDone ? "☑" : "☐"
                color: Theme.textDim
                font.family: Theme.fontFamily
                font.pixelSize: Theme.proseFontSize
            }

            RichTextItem {
                id: taskText
                x: checkText.x + checkText.implicitWidth + 7
                width: Math.max(parent.width - x, 1)
                height: implicitHeight
                cache: LatexCache
                text: parent.blk ? parent.blk.blockText : ""
                fontFamily: Theme.fontFamily
                monoFamily: Theme.fontMono
                pixelSize: Theme.proseFontSize
                color: parent.isDone ? Theme.textDim : Theme.text
                linkColor: Theme.accent
                strikeout: parent.isDone
                onLinkActivated: url => root.linkActivated(url)
                onCopyRequested: latex => root.copyRequested(latex)
            }
        }
    }

    Component {
        id: quoteComp
        Item {
            readonly property var blk: parent ? parent.block : null
            implicitHeight: quoteText.implicitHeight

            Rectangle {
                width: 2
                height: parent.implicitHeight
                color: Qt.rgba(Theme.text.r, Theme.text.g, Theme.text.b, 0.28)
                radius: Theme.quoteBarRadius
            }

            RichTextItem {
                id: quoteText
                x: 12
                width: Math.max(parent.width - 12, 1)
                height: implicitHeight
                cache: LatexCache
                text: parent.blk ? parent.blk.blockText : ""
                fontFamily: Theme.fontFamily
                monoFamily: Theme.fontMono
                pixelSize: Theme.proseFontSize
                color: Theme.textDim
                linkColor: Theme.accent
                onLinkActivated: url => root.linkActivated(url)
                onCopyRequested: latex => root.copyRequested(latex)
            }
        }
    }

    Component {
        id: codeComp
        Rectangle {
            readonly property var blk: parent ? parent.block : null
            implicitHeight: codeText.implicitHeight + 20
            color: Qt.rgba(Theme.text.r, Theme.text.g, Theme.text.b, 0.06)
            radius: Theme.codeRadius

            RichTextItem {
                id: codeText
                x: 10
                y: 10
                width: Math.max(parent.width - 20, 1)
                height: implicitHeight
                text: parent.blk ? parent.blk.blockText : ""
                fontFamily: Theme.fontMono
                monoFamily: Theme.fontMono
                pixelSize: Theme.smallFontSize
                color: Theme.text
                plainMode: true
            }

            Text {
                visible: parent.blk && parent.blk.language !== ""
                anchors.top: parent.top
                anchors.right: parent.right
                anchors.topMargin: 6
                anchors.rightMargin: 8
                text: parent.blk ? parent.blk.language : ""
                color: Theme.textDim
                font.family: Theme.fontMono
                font.pixelSize: Theme.microFontSize
                font.weight: Font.Medium
            }
        }
    }

    Component {
        id: mathComp
        Item {
            id: mathRoot
            readonly property var blk: parent ? parent.block : null
            implicitHeight: formulaFlick.height + 8

            Flickable {
                id: formulaFlick
                y: 4
                width: parent.width
                height: formulaItem.implicitHeight
                contentWidth: Math.max(formulaItem.implicitWidth, width)
                contentHeight: formulaItem.implicitHeight
                clip: true
                interactive: contentWidth > width
                boundsBehavior: Flickable.StopAtBounds

                FormulaItem {
                    id: formulaItem
                    width: formulaFlick.contentWidth
                    height: implicitHeight
                    cache: LatexCache
                    source: mathRoot.blk ? mathRoot.blk.blockText : ""
                    fontFamily: Theme.fontMono
                    pixelSize: Theme.headingFontSize
                    color: Theme.text
                    display: true
                    onCopyRequested: latex => root.copyRequested(latex)
                }
            }
        }
    }

    Component {
        id: tableComp
        MarkdownTableItem {
            readonly property var blk: parent ? parent.block : null
            width: parent ? parent.width : 0
            height: implicitHeight
            cache: LatexCache
            header: blk ? blk.tableHeader : []
            align: blk ? blk.tableAlign : []
            rows: blk ? blk.tableRows : []
            fontFamily: Theme.fontFamily
            monoFamily: Theme.fontMono
            pixelSize: Theme.tableFontSize
            color: Theme.text
            linkColor: Theme.accent
            onLinkActivated: url => root.linkActivated(url)
            onCopyRequested: latex => root.copyRequested(latex)
        }
    }

    Component {
        id: ruleComp
        Item {
            implicitHeight: 9
            Rectangle {
                y: 4
                width: parent.width
                height: 1
                color: Qt.rgba(Theme.text.r, Theme.text.g, Theme.text.b, 0.12)
            }
        }
    }

    Component {
        id: plainComp
        RichTextItem {
            readonly property var blk: parent ? parent.block : null
            width: parent ? parent.width : 0
            height: implicitHeight
            cache: LatexCache
            text: blk ? blk.blockText : ""
            fontFamily: blk && blk.monospace ? Theme.fontMono : Theme.fontFamily
            monoFamily: Theme.fontMono
            pixelSize: blk && blk.monospace ? Theme.smallFontSize : Theme.proseFontSize
            color: Theme.text
            plainMode: true
        }
    }
}
