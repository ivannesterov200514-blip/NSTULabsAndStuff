let offset = 0
const limit = 10
let filters = new URLSearchParams()
let request = 0

async function showEvent(id) {
    try {
        const e = await getJSON("/api/events/" + encodeURIComponent(id))
        const fields = byId("fields")
        fields.replaceChildren()
        addRow(fields, ["ID",e.id])
        addRow(fields, ["Агент",e.agent])
        addRow(fields, ["Хост",e.host])
        addRow(fields, ["Пользователь",e.username])
        addRow(fields, ["Процесс",e.process])
        addRow(fields, ["Тип",e.event_type])
        addRow(fields, ["Уровень",e.severity])
        addRow(fields, ["Время",dateText(e.timestamp)])
        addRow(fields, ["Сообщение",e.message])
        byId("card").showModal()
    } catch (error) {
        byId("error").textContent = error.message
    }
}

async function loadPage(start) {
    const current = ++request
    const params = new URLSearchParams(filters)
    params.set("limit", limit)
    params.set("offset", start)
    byId("error").textContent = ""
    byId("rows").replaceChildren()
    byId("count").textContent = "Загрузка…"
    byId("prev").disabled = true
    byId("next").disabled = true
    byId("json").removeAttribute("href")
    byId("csv").removeAttribute("href")

    try {
        const data = await getJSON("/api/events?" + params)
        if (current !== request) return
        offset = start
        for (const e of data.items) {
            const row = addRow(byId("rows"), ["", dateText(e.timestamp), e.host, e.username, e.process, e.event_type, e.severity])
            const button = document.createElement("button")
            button.className = "link"
            button.textContent = e.id
            row.cells[0].append(button)
            row.onclick = () => showEvent(e.id)
        }

        const end = offset + data.items.length
        byId("count").textContent = data.items.length ? "Показано " + (offset+1) + "–" + end + " из " + data.pagination.total : "Событий нет"
        byId("prev").disabled = offset === 0
        byId("next").disabled = !data.pagination.has_more
        for (const format of ["json","csv"]) {
            byId(format).href = "/api/events/export?format=" + format + "&" + filters
        }
    } catch (error) {
        if (current !== request) return
        byId("count").textContent = ""
        byId("error").textContent = error.message
    }
}

byId("filters").onsubmit = function(event) {
    event.preventDefault()
    filters = new URLSearchParams()
    for (const [name,value] of new FormData(this)) {
        if (!value) continue
        if (name === "from" || name === "to") {
            filters.set(name, new Date(value).toISOString())
        } else {
            filters.set(name, value)
        }
    }
    loadPage(0)
}

byId("filters").onreset = function() {
    filters = new URLSearchParams()
    loadPage(0)
}
byId("prev").onclick = () => loadPage(Math.max(0,offset-limit))
byId("next").onclick = () => loadPage(offset+limit)
loadPage(0)
