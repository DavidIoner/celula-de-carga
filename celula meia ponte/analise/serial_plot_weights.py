import argparse
import csv
import os
import re
import sys
import time
from datetime import datetime
from decimal import Decimal

import matplotlib.pyplot as plt
from matplotlib.animation import FuncAnimation

try:
    import serial
    from serial import SerialException
    from serial.tools import list_ports
except ImportError:
    print("Módulo pyserial não encontrado. Instale com: pip install pyserial")
    sys.exit(1)
except Exception:
    print("Erro importando pyserial. Verifique se não há arquivo local chamado serial.py.")
    sys.exit(1)

WEIGHT_PATTERN = re.compile(r"Peso:\s*([-+]?[0-9]+\.[0-9]{3})\s*kg", re.IGNORECASE)


def parse_args():
    parser = argparse.ArgumentParser(
        description="Leia peso da porta serial, exiba gráfico em tempo real e salve em CSV."
    )
    parser.add_argument(
        "--port",
        default=None,
        help="Porta serial (ex: COM3 ou /dev/ttyUSB0). Se não informado, pede interativamente.",
    )
    parser.add_argument(
        "--baudrate",
        type=int,
        default=115200,
        help="Taxa de transmissão serial. Padrão: 115200.",
    )
    parser.add_argument(
        "--outfile",
        default=None,
        help="Arquivo CSV de saída. Se não informado, usa analise/data/weights_<timestamp>.csv.",
    )
    parser.add_argument(
        "--max-points",
        type=int,
        default=200,
        help="Número máximo de pontos mantidos no gráfico.",
    )
    return parser.parse_args()


def create_output_path(outfile):
    if outfile:
        return outfile

    base_dir = os.path.join(os.path.dirname(__file__), "data")
    os.makedirs(base_dir, exist_ok=True)
    timestamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    return os.path.join(base_dir, f"weights_{timestamp}.csv")


def choose_port(ports):
    print("Portas seriais detectadas:")
    for idx, p in enumerate(ports, start=1):
        print(f"  {idx}: {p.device} ({p.description})")

    while True:
        choice = input("Escolha a porta pelo número ou informe o nome da porta: ").strip()
        if not choice:
            continue
        if choice.isdigit():
            index = int(choice) - 1
            if 0 <= index < len(ports):
                return ports[index].device
            print("Número inválido. Tente novamente.")
            continue
        return choice


def open_serial(port, baudrate):
    while True:
        if not port:
            ports = list(list_ports.comports())
            if ports:
                port = choose_port(ports)
            else:
                port = input("Nenhuma porta serial detectada. Informe a porta (ex: COM3 ou /dev/ttyUSB0): ").strip()

        if not port:
            print("Porta serial não informada. Abortando.")
            sys.exit(1)

        try:
            ser = serial.Serial(port, baudrate, timeout=0.1)
            print(f"Conectado em {port} a {baudrate} baud.")
            return ser
        except SerialException as exc:
            print(f"Erro ao abrir porta serial: {exc}")
            retry = input("Deseja tentar outra porta? (s/n): ").strip().lower()
            if retry != "s":
                print("Abortando conexão serial.")
                sys.exit(1)
            port = None


def extract_weight(line):
    match = WEIGHT_PATTERN.search(line)
    if not match:
        return None

    weight_str = match.group(1)
    try:
        return Decimal(weight_str), weight_str
    except Exception:
        return None


def main():
    args = parse_args()
    outfile = create_output_path(args.outfile)
    ser = open_serial(args.port, args.baudrate)

    times = []
    weights = []
    csv_file = open(outfile, mode="w", newline="", encoding="utf-8")
    writer = csv.writer(csv_file)
    print(f"Salvando pesos em: {outfile}")

    fig, ax = plt.subplots()
    line_plot, = ax.plot([], [], marker="o", linestyle="-", color="tab:blue")
    ax.set_title("Peso em tempo real")
    ax.set_xlabel("Amostra")
    ax.set_ylabel("Peso (kg)")
    ax.grid(True)

    def update(frame):
        new_value = False
        while True:
            raw_line = ser.readline().decode(errors="ignore").strip()
            if not raw_line:
                break

            print(f"Serial recebido: {raw_line}")
            result = extract_weight(raw_line)
            if result is None:
                continue

            weight_dec, weight_str = result
            weights.append(float(weight_dec))
            writer.writerow([weight_str])
            csv_file.flush()
            new_value = True
            print(f"Peso recebido: {weight_str} kg")

            if len(weights) > args.max_points:
                weights[:] = weights[-args.max_points:]

        if not new_value:
            return line_plot,

        x = list(range(1, len(weights) + 1))
        line_plot.set_data(x, weights)
        ax.set_xlim(1, max(10, len(weights)))
        min_w = min(weights)
        max_w = max(weights)
        margin = max((max_w - min_w) * 0.1, 0.001)
        ax.set_ylim(min_w - margin, max_w + margin)
        ax.figure.canvas.draw_idle()
        return line_plot,

    ani = FuncAnimation(fig, update, interval=200, blit=False)

    try:
        plt.tight_layout()
        plt.show()
    except KeyboardInterrupt:
        print("Interrompido pelo usuário.")
    finally:
        csv_file.close()
        ser.close()
        print("Conexão serial fechada e arquivo salvo.")


if __name__ == "__main__":
    main()
