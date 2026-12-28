package ink.knowledge.util.factory

/** Notes laid out as Excalidraw plugin 2.30.1 writes them. */
object DrawingFactory {
    const val SCENE = """{"type":"excalidraw","version":2,
"source":"https://github.com/zsviczian/obsidian-excalidraw-plugin/releases/tag/2.30.1",
"elements":[
{"id":"r3ctAngl","type":"rectangle","x":-20.5,"y":0,"width":180,"height":70,"version":7,"isDeleted":false,
"boundElements":[{"type":"text","id":"b0undTxt"}],"link":null},
{"id":"b0undTxt","type":"text","x":-10,"y":10,"width":90,"height":50,"version":9,"isDeleted":false,"containerId":"r3ctAngl",
"text":"Plan the\nweek ✎","originalText":"Plan the week ✎","rawText":"Plan the week ✎"},
{"id":"l1nkText","type":"text","x":0,"y":120,"width":50,"height":25,"version":3,"isDeleted":false,"containerId":null,
"text":"Home","originalText":"Home","rawText":"[[Home]]"},
{"id":"fr33draw","type":"freedraw","x":10,"y":200,"width":40,"height":20,"version":2,"isDeleted":false,
"points":[[0,0],[20,1.25e-7],[40,20]],"pressures":[0.3,0.6,0.4],"simulatePressure":false},
{"id":"1mageElm","type":"image","fileId":"a1b2c3","x":0,"y":300,"width":64,"height":64,"version":1,"isDeleted":false},
{"id":"futur3El","type":"hologram","depth":1.5,"customData":{"kept":true}}],
"appState":{"theme":"light","viewBackgroundColor":"#ffffff","gridSize":null},"files":{}}"""

    /** [SCENE] tab-indented, then packed by lz-string 1.5.0. */
    private const val PACKED = """
        N4KAkARALgngDgUwgLgAQQQDwMYEMA2AlgCYBOuA7hADTgQBuCpAzoQPYB2KqATLZMzYBXUtiRoIACyhQ4zZAHoFAc0JRJQgEYA6bGwC2CgF7N6hbEcK4OCtptbErHAL
        RY8RMpWdx8Q1TdIEfARcZgRmBShcZQUebQBmAAZtAEYaOiCEfQQOKGZuAG1wMFAwMogSbghSeOwoAEEOZXx0sshYRCrAuutmpH5yzG5nHmSAVgHIGG5EyYgKEnVuFIAO
        WeLISQRCZWluAHZ1toYmVk4DucJmABFMqARibgAzAjC5zWEOYgBRYOzc/JoIptEobcodcToe6YKCtEEVR4STSJIRfAAqMIgYIAvhsALpzIgcADW3A4Qnw+GK2IGpXKlS
        RKPRmLmEKq0NhcyGaGcKSO5WmaD5cwWxCWaAAnPzNttdrC0GNpScWOwuJLLjc7g9nq8EHM9LlcIQOEwAJKI9A1OqNZpw9pYeXoAAK+GsqHUCAAOhwKAgEMTUIA4cjtED
        YpB2xoIaIdVRdbo9qF9/qDIfIFGjmIkcY47q2ib9AeD1NpGwRVXwKRJGc5pbZEg5Ie5qCVgtQKVGIsWkm4irmWx2ezQPAmpcYKvOaHiGtuwXuFpe+DepYNUWNZot5Mpr
        JjEgAEgZ+qWwxGOFGd+h99lU5Rq1UCgVLwg8XisWUacU6ZAGegnjV4p4qFZeBIQgX8/QAxtlhbbhRiVUVxVQAAWJV+zlGClTHM41V4actXnXU5jgNhjTyQowWBEFpTKR
        IwQJciwTADsGJSbRhwQZx9loyYwAotpkO4xiaJBPF8UIwJmGYERwjIyiEm45IADZ5O0RDRNLVh9ApXB7idcTJMCHVFwQYsP1Lb8IBSfRogQX59BDOt0EIKzlEPY4nkIY
        JzSqXAUk0HhsHiSC0GgydEjgrtuAUxC+1lQdUCiuZMNVZZcNnbU0AXMITLKT8ywkJ4hCgER4l+ezgKqSQ2HwNhlHIOy5mIBA4AQliR2ObAhGYKADGubTcG4T9IGJJrHS
        gUghGMtpcTfcA6MgXA4DgABlKJ7gG4poC2K8JCINCBgYQgEAoAAhXBsGJWrPmIABhKqwyqABiJ5npeuEIFqkglsIIxIU3KkwHfSB3OCQFUGAXFsSAA==
    """

    const val HEADER =
        "---\n\nexcalidraw-plugin: parsed\ntags: [excalidraw]\n\n---\n==⚠  Switch to EXCALIDRAW VIEW ⚠==\n\n\n# Excalidraw Data\n\n"

    const val TEXTS = "## Text Elements\nPlan the week ✎ ^b0undTxt\n\n[[Home]] ^l1nkText\n\n"

    const val FILES = "## Embedded Files\na1b2c3: [[image.png]]\n\n"

    val compressed = note("compressed-json", PACKED.filterNot(Char::isWhitespace).chunked(256).joinToString("\n\n"))

    fun plain(
        scene: String = SCENE,
        texts: String = TEXTS,
        files: String = FILES,
    ) = note("json", scene, texts, files)

    private fun note(
        format: String,
        content: String,
        texts: String = TEXTS,
        files: String = FILES,
    ) = "$HEADER$texts$files%%\n## Drawing\n```$format\n$content\n```\n%%"
}
