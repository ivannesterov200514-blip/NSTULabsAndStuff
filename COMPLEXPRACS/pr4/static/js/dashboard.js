function table(id, columns, rows) {
    const table = document.createElement("table")
    const header = table.createTHead().insertRow()
    for (const column of columns) {
        const cell = document.createElement("th")
        cell.textContent = column
        header.append(cell)
    }
    const body = table.createTBody()
    for (const row of rows) addRow(body, row)
    if (!rows.length) addRow(body, ["Нет данных"]).cells[0].colSpan = columns.length
    byId(id).replaceChildren(table)
}

function sorted(counts) {
    return Object.entries(counts).sort((a,b) => b[1] - a[1])
}

function chart(id, rows, horizontal) {
    const old = Chart.getChart(id)
    if (old) old.destroy()

    new Chart(byId(id), {
        type: "bar",
        data: {
            labels: rows.map(row => row[0]),
            datasets: [{label: "События", data: rows.map(row => row[1]), backgroundColor: "#369c80"}]
        },
        options: {
            indexAxis: horizontal ? "y" : "x",
            maintainAspectRatio: false,
            animation: false,
            plugins: {legend: {display: false}},
            scales: {
                [horizontal ? "x" : "y"]: {beginAtZero: true, ticks: {precision: 0}}
            }
        }
    })
}

async function updateDashboard() {
    try {
        const data = await getJSON("/api/dashboard")
        const total = Object.values(data.event_types).reduce((sum, count) => sum + count, 0)
        byId("summary").textContent = "За последние 24 часа — " + total + " событий"
        table("agents", ["Агент","Последняя активность"], data.agents.map(a => [a.agent, dateText(a.last_seen)]))
        table("hosts", ["Хост","События"], sorted(data.hosts))
        table("users", ["Пользователь","События"], sorted(data.users).slice(0,10))
        table("processes", ["Процесс","События"], sorted(data.processes).slice(0,10))
        table("logins", ["Время","Пользователь","Результат"], data.last_logins.map(e =>
            [dateText(e.timestamp), e.username, e.event_type === "login_success" ? "Успешно" : "Ошибка"]))
        chart("types", sorted(data.event_types).slice(0,10), true)
        const levels = ["info","low","medium","high","critical"]
        chart("levels", levels.map(level => [level, data.severity[level] || 0]), true)
        chart("hours", data.hourly_events.map(h => [h.hour, h.count]), false)
        byId("error").textContent = ""
    } catch (error) {
        byId("summary").textContent = ""
        byId("error").textContent = "Не удалось обновить данные. " + error.message
    }
    setTimeout(updateDashboard, 5000)
}

updateDashboard()
