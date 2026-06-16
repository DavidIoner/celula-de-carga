import os
import csv
from pathlib import Path
import matplotlib.pyplot as plt


def list_data_files():
    """Lista todos os arquivos CSV na pasta data/"""
    data_dir = Path(__file__).parent / "data"
    
    if not data_dir.exists():
        print(f"Pasta {data_dir} não encontrada.")
        return []
    
    csv_files = sorted(data_dir.glob("*.csv"))
    return csv_files


def select_file():
    """Permite o usuário selecionar um arquivo de dados"""
    files = list_data_files()
    
    if not files:
        print("Nenhum arquivo CSV encontrado na pasta 'data'.")
        return None
    
    print("\nArquivos disponíveis:")
    for idx, file in enumerate(files, start=1):
        print(f"  {idx}: {file.name}")
    
    while True:
        try:
            choice = input("\nEscolha o número do arquivo (ou 0 para cancelar): ").strip()
            choice_num = int(choice)
            
            if choice_num == 0:
                return None
            
            if 1 <= choice_num <= len(files):
                return files[choice_num - 1]
            else:
                print("Número inválido. Tente novamente.")
        except ValueError:
            print("Entrada inválida. Digite um número.")


def get_step():
    """Solicita o passo para leitura dos dados"""
    while True:
        try:
            step = input("\nDefina o passo (padrão 1 - pega cada ponto): ").strip()
            
            if not step:
                return 1
            
            step_num = int(step)
            
            if step_num < 1:
                print("O passo deve ser >= 1.")
                continue
            
            return step_num
        except ValueError:
            print("Entrada inválida. Digite um número inteiro.")


def load_data(file_path, step=1):
    """Carrega os dados do arquivo CSV com o passo especificado"""
    weights = []
    timestamps = []
    
    try:
        with open(file_path, 'r', encoding='utf-8') as f:
            reader = csv.reader(f)
            rows = list(reader)
            
            # Pula a primeira linha se for cabeçalho (se tiver números)
            start_idx = 0
            if rows and len(rows) > 0:
                try:
                    float(rows[0][0])
                except (ValueError, IndexError):
                    # Primeira linha é cabeçalho
                    start_idx = 1
            
            # Lê os dados com o passo
            for idx in range(start_idx, len(rows), step):
                try:
                    if len(rows[idx]) == 0:
                        continue
                    
                    # Se tem apenas 1 coluna, é só o peso
                    if len(rows[idx]) == 1:
                        weight = float(rows[idx][0])
                        weights.append(weight)
                        timestamps.append(str(idx))  # usa índice como timestamp
                    # Se tem 2+ colunas, primeira é timestamp, segunda é peso
                    elif len(rows[idx]) >= 2:
                        try:
                            timestamp = rows[idx][0]
                            weight = float(rows[idx][1])
                            timestamps.append(timestamp)
                            weights.append(weight)
                        except (ValueError, IndexError):
                            continue
                except (ValueError, IndexError):
                    continue
    
    except Exception as e:
        print(f"Erro ao ler arquivo: {e}")
        return None, None
    
    return timestamps, weights


def plot_data(timestamps, weights, file_name, step):
    """Plota os dados de peso"""
    if not weights:
        print("Nenhum dado para plotar.")
        return
    
    fig, ax = plt.subplots(figsize=(12, 6))
    
    # Plota os dados
    x_axis = range(len(weights))
    ax.plot(x_axis, weights, marker='o', linestyle='-', linewidth=1, markersize=4, color='tab:blue')
    
    # Configuração do gráfico
    ax.set_title(f"Leitura de Peso - {file_name}\n(Passo: {step})", fontsize=14, fontweight='bold')
    ax.set_xlabel("Amostra", fontsize=12)
    ax.set_ylabel("Peso (kg)", fontsize=12)
    ax.grid(True, alpha=0.3)
    
    # Estatísticas
    min_weight = min(weights)
    max_weight = max(weights)
    avg_weight = sum(weights) / len(weights)
    
    # Adiciona texto com estatísticas
    stats_text = f"Min: {min_weight:.3f} kg\nMáx: {max_weight:.3f} kg\nMéd: {avg_weight:.3f} kg\nPontos: {len(weights)}"
    ax.text(0.02, 0.98, stats_text, transform=ax.transAxes, fontsize=10,
            verticalalignment='top', bbox=dict(boxstyle='round', facecolor='wheat', alpha=0.8))
    
    plt.tight_layout()
    plt.show()


def main():
    print("=" * 50)
    print("Visualizador de Dados de Peso")
    print("=" * 50)
    
    # Seleciona arquivo
    file_path = select_file()
    if file_path is None:
        print("Nenhum arquivo selecionado. Encerrando.")
        return
    
    print(f"Arquivo selecionado: {file_path.name}")
    
    # Obtém o passo
    step = get_step()
    print(f"Passo: {step} (pegando 1 leitura a cada {step})")
    
    # Carrega dados
    print("Carregando dados...")
    timestamps, weights = load_data(file_path, step)
    
    if weights is None:
        print("Falha ao carregar dados.")
        return
    
    if not weights:
        print("Nenhum dado encontrado no arquivo.")
        return
    
    print(f"Dados carregados: {len(weights)} pontos")
    
    # Plota
    plot_data(timestamps, weights, file_path.name, step)


if __name__ == "__main__":
    main()
