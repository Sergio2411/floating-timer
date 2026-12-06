<div align="center">
  <img src="icon.png" alt="Icono de Temporizador" width="84" />
  <h1>Temporizador — Floating Timer for Linux</h1>
  <p>
    Aplicación de escritorio nativa, ligera y sin navegador, escrita en <strong>C + GTK3 + Cairo</strong>.<br/>
    Ventana compacta (224×268 px), flotante y siempre visible sobre tus demás aplicaciones.
  </p>

  ![C](https://img.shields.io/badge/C-11-00599C?style=flat-square&logo=c&logoColor=white)
  ![GTK3](https://img.shields.io/badge/GTK-3.0-4A86CF?style=flat-square&logo=gnome&logoColor=white)
  ![Cairo](https://img.shields.io/badge/Graphics-Cairo-orange?style=flat-square)
  ![License](https://img.shields.io/badge/License-MIT-green?style=flat-square)
</div>

---

## 📸 Capturas de pantalla

### Estados del temporizador
![Estados de Temporizador](assets/showcase.png)

### Diálogo de configuración y presets rápidos
<p align="center">
  <img src="assets/timer-config.png" alt="Ventana de configuración" width="380" />
</p>

---

## ✨ Características

- **Ventana minimalista y flotante (224×268 px)**: siempre visible por defecto (alternable con el botón de chincheta 📌) y recuerda su última posición en pantalla.
- **Anillo de progreso con Cairo**: trazo suave de 28 px que cambia progresivamente de color (**azul → ámbar → rojo**) y pulsa al llegar a cero.
- **Interfaz limpia**: 3 botones principales (**Iniciar/Pausar**, **Restablecer**, **Configurar**) y barra superior compacta con chincheta, silencio, minimizar y cerrar.
- **Configuración independiente**: ajusta **Horas, Minutos y Segundos**, elige presets rápidos (`1m`, `5m`, `10m`, `15m`, `30m`, `1h`) y define **cuántos segundos sonará la alarma** (`0` = continuo hasta detener).
- **Ajuste rápido con ratón**: usa la rueda del ratón sobre el anillo para sumar o restar `±1 min` (`Shift` + rueda para `±10 s`).
- **Sonido nativo con `libcanberra`**: reproduce avisos sonoros del escritorio al finalizar (sin notificaciones intrusivas).
- **Persistencia automática**: guarda duración, tiempo de alarma, posición de ventana, estado *siempre visible* y sonido en `~/.config/temporizador/config.ini`.
- **Cero bloat**: sin Electron, sin WebView y sin JavaScript.

---

## ⌨️ Atajos y controles

| Atajo / Acción | Función |
| :--- | :--- |
| `Espacio` | Iniciar / Pausar |
| `R` | Restablecer contador |
| `+` / `-` | Añadir o restar 1 minuto |
| `E` / `C` / Clic derecho en el anillo | Abrir ventana de **Configurar** |
| `M` | Silenciar / activar sonido |
| `P` | Alternar *siempre visible* |
| `Esc` | Minimizar ventana |
| Rueda del ratón (sobre el anillo) | Ajustar `±1 min` (`Shift` + rueda: `±10 s`) |

---

## 📦 Dependencias

### Arch / CachyOS
```bash
sudo pacman -S --needed base-devel gtk3 libcanberra librsvg
```

### Debian / Ubuntu
```bash
sudo apt install build-essential libgtk-3-dev libcanberra-dev librsvg2-bin
```

---

## 🛠️ Compilar e instalar

```bash
git clone https://github.com/Sergio2411/floating-timer.git
cd floating-timer
make
```

### Ejecutar directamente
```bash
./temporizador
```

### Instalar en el menú de aplicaciones
```bash
make install
```
Copia el binario a `~/.local/bin/temporizador`, el lanzador `.desktop` a `~/.local/share/applications/` y el icono al tema `hicolor`.

### Desinstalar
```bash
make uninstall
```

---

## 💻 Opciones de línea de comandos

| Opción | Descripción |
| :--- | :--- |
| `--segundos <N>` | Inicia con una duración de `<N>` segundos. |
| `--iniciar` | Arranca la cuenta regresiva automáticamente al abrir. |
| `--sin-siempre-visible` | Desactiva el modo *always on top* al iniciar. |
| `--silenciar` | Inicia con el sonido desactivado. |

Ejemplo:
```bash
./temporizador --segundos 90 --iniciar
```

---

## 📁 Estructura del proyecto

```text
floating-timer/
├── assets/
│   ├── showcase.png
│   ├── timer-amber.png
│   ├── timer-config.png
│   ├── timer-finished.png
│   ├── timer-idle.png
│   ├── timer-red.png
│   └── timer-running.png
├── src/
│   └── temporizador.c
├── Makefile
├── icon.svg
├── icon.png
├── temporizador.desktop
├── LICENSE
└── README.md
```

---

## 📄 Licencia

Distribuido bajo la licencia [MIT](LICENSE).
