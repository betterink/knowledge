pragma ComponentBehavior: Bound
import QtQml
import StateCounter

QtObject {
    readonly property string title: Counter.title
    readonly property int first: Counter.count
    readonly property QtObject second: QtObject {
        id: secondary
        readonly property int count: Counter.count
    }
    readonly property alias secondCount: secondary.count

    function increment() {
        Counter.increment()
    }
}
