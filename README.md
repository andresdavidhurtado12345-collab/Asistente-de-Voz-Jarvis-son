cat << 'EOF' > README.md
# Asistente de Voz Local (Termux C++)

Asistente de voz sin conexión escrito en C++17 que graba audio con `rec`, transcribe con `whisper-cli`, genera respuestas con `llama-cli` (Qwen 2.5 1.5B) y reproduce voz con `piper`.

## Requisitos
- `g++` (C++17)
- `rec` (`sox`)
- `script` (`util-linux`)
- `whisper-cli` (`whisper.cpp`)
- `llama-cli` (`llama.cpp`)
- `piper` (`piper-tts-cli 2.0`)

## Estructura de modelos esperada
- `~/voice-assistant-cpp/models/whisper/ggml-base.bin`
- `~/voice-assistant-cpp/models/qwen/qwen2.5-1.5b-instruct-q4_k_m.gguf`
- `~/voice-assistant-cpp/models/piper/` (`es_MX-claude-high`)

## Compilación y ejecución
```bash
cd ~/voice-assistant-cpp
g++ -std=c++17 -O2 main.cpp -o asistente
./asistente
