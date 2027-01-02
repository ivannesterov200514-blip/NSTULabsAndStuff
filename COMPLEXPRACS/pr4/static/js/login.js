document.getElementById("loginForm").onsubmit = async function(event) {
    event.preventDefault()
    const login = document.getElementById("login").value
    const password = document.getElementById("password").value
    const error = document.getElementById("error")
    const bytes = new TextEncoder().encode(login + ":" + password)
    const token = btoa(String.fromCharCode(...bytes))

    try {
        const response = await fetch("/api/login", {
            method: "POST",
            headers: {Authorization: "Basic " + token}
        })
        if (response.ok) {
            location.replace("/dashboard")
        } else {
            error.textContent = (await response.json()).error
        }
    } catch {
        error.textContent = "Нет связи с сервером"
    }
}
