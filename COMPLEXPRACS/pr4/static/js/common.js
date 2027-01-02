function byId(id) {
    return document.getElementById(id)
}

async function getJSON(url) {
    const response = await fetch(url, {cache: "no-store", headers: {"X-Requested-With": "fetch"}})
    if (response.status === 401) {
        location.replace("/login")
        throw new Error("Сессия истекла")
    }
    const data = await response.json()
    if (!response.ok) throw new Error(data.error)
    return data
}

function addRow(table, values) {
    const row = table.insertRow()
    for (const value of values) row.insertCell().textContent = value
    return row
}

function dateText(value) {
    return new Date(value).toLocaleString("ru-RU")
}

window.onpageshow = function(event) {
    if (event.persisted) location.reload()
}
