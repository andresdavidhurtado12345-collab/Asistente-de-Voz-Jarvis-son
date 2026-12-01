#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <regex>
#include <sstream>
#include <string>

namespace fs = std::filesystem;

const std::string HOME_DIR        = std::getenv("HOME") ? std::getenv("HOME") : "/data/data/com.termux/files/home";
const std::string RAW_M4A         = HOME_DIR + "/live.m4a";
const std::string AUDIO_IN        = HOME_DIR + "/input.wav";
const std::string QWEN_OUT        = HOME_DIR + "/qwen_out.txt";
const std::string WHISPER_MODEL   = HOME_DIR + "/voice-assistant-cpp/models/whisper/ggml-base.bin";
const std::string QWEN_MODEL      = HOME_DIR + "/voice-assistant-cpp/models/qwen/qwen2.5-1.5b-instruct-q4_k_m.gguf";
const std::string PIPER_BIN       = "/data/data/com.termux/files/usr/bin/piper";
const std::string PIPER_VOICE_DIR = HOME_DIR + "/voice-assistant-cpp/models/piper";
const std::string PIPER_VOICE_ID  = "es_MX-claude-high";

std::string exec_capture(const std::string& cmd) {
    std::array<char, 1024> buffer{};
    std::string result;
    std::unique_ptr<FILE, decltype(&pclose)> pipe(popen(cmd.c_str(), "r"), pclose);
    if (!pipe) return "";
    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe.get()) != nullptr) {
        result += buffer.data();
    }
    return result;
}

std::string clean_for_tts(const std::string& raw) {
    std::string text = raw;
    text = std::regex_replace(text, std::regex("<\\|[^|]+\\|>"), " ");
    text = std::regex_replace(text, std::regex("[*#`_]"), "");
    text = std::regex_replace(text, std::regex("[\\r\\n]+"), ". ");
    text = std::regex_replace(text, std::regex("\\s+"), " ");

    size_t start = text.find_first_not_of(" \t.");
    if (start == std::string::npos) return "";
    size_t end = text.find_last_not_of(" \t");
    return text.substr(start, end - start + 1);
}

std::string escape_quotes(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '"' || c == '\\' || c == '$' || c == '`') out += '\\';
        out += c;
    }
    return out;
}

std::string normalize_pty_line(const std::string& raw_line) {
    std::string s = raw_line;
    size_t cr = s.rfind('\r');
    if (cr != std::string::npos) {
        s = s.substr(cr + 1);
    }
    s = std::regex_replace(s, std::regex("\\x1B\\[[0-9;?]*[ -/]*[@-~]"), "");
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) {
        s.pop_back();
    }
    return s;
}

bool is_banner_or_meta_line(const std::string& line) {
    if (line.empty()) return true;
    if (line.find("Script started on") != std::string::npos ||
        line.find("Script done on") != std::string::npos ||
        line.find("COMMANDEXITCODE") != std::string::npos ||
        line.find("Loading model") != std::string::npos ||
        line.find("build :") != std::string::npos ||
        line.find("model :") != std::string::npos ||
        line.find("ftype :") != std::string::npos ||
        line.find("modalities :") != std::string::npos ||
        line.find("available commands:") != std::string::npos ||
        line.find("/exit") != std::string::npos ||
        line.find("/regen") != std::string::npos ||
        line.find("/clear") != std::string::npos ||
        line.find("/read") != std::string::npos ||
        line.find("/glob") != std::string::npos ||
        line.find("▄▄") != std::string::npos ||
        line.find("██") != std::string::npos ||
        line.find("▀▀") != std::string::npos) {
        return true;
    }
    return false;
}

bool record_audio(int seconds = 10) {
    fs::remove(RAW_M4A);
    fs::remove(AUDIO_IN);

    std::cout << "\n>>> HABLA AHORA (" << seconds << "s) <<<\n" << std::flush;
    std::string rec_cmd =
        "termux-microphone-record -q >/dev/null 2>&1; "
        "termux-microphone-record -f \"" + RAW_M4A + "\" -l " + std::to_string(seconds) +
        " && sleep " + std::to_string(seconds + 1);

    int code = std::system(rec_cmd.c_str());
    std::cout << ">>> Fin de grabación <<<\n" << std::flush;

    if (code != 0) {
        std::cerr << "[Error rec] Código de salida: " << code << "\n";
        return false;
    }

    std::string conv_cmd =
        "ffmpeg -y -loglevel error -i \"" + RAW_M4A + "\" "
        "-af \"volume=10dB,alimiter=limit=0.9\" -ar 16000 -ac 1 -c:a pcm_s16le \"" + AUDIO_IN + "\"";

    if (std::system(conv_cmd.c_str()) != 0 || !fs::exists(AUDIO_IN) || fs::file_size(AUDIO_IN) <= 44) {
        std::cerr << "[Error ffmpeg] No se pudo generar input.wav.\n";
        return false;
    }
    return true;
}

std::string transcribe_audio() {
    std::cout << "[Whisper] Transcribiendo...\n" << std::flush;
    std::string cmd = "whisper-cli -m \"" + WHISPER_MODEL + "\" -l es -nt -t 4 -f \"" + AUDIO_IN + "\" 2>/dev/null";
    return clean_for_tts(exec_capture(cmd));
}

std::string ask_llm(const std::string& user_text) {
    std::cout << "[Qwen] Pensando...\n" << std::flush;
    const std::string instruction =
        "Eres Jarvis-son, un asistente de voz amable, claro y cortés. Responde siempre en español "
        "sin listas ni formato markdown y con información centrada y certera.";
    std::string prompt = instruction + " Usuario dice: " + user_text;

    std::string safe_prompt = escape_quotes(prompt);
    std::remove(QWEN_OUT.c_str());

    std::string cmd =
        "script -q -c \"llama-cli -m \\\"" + QWEN_MODEL + "\\\" "
        "-p \\\"" + safe_prompt + "\\\" "
        "-n 250 -c 4096 -t 4 --temp 0.6 --single-turn\" \"" + QWEN_OUT + "\" >/dev/null 2>&1";

    std::system(cmd.c_str());

    std::ifstream ifs(QWEN_OUT, std::ios::binary);
    if (!ifs.is_open()) {
        std::cerr << "[Error Qwen] No se pudo abrir el archivo de salida.\n";
        return "";
    }

    std::ostringstream raw_buf;
    raw_buf << ifs.rdbuf();
    std::string content = std::regex_replace(raw_buf.str(), std::regex("\r\n"), "\n");

    std::istringstream iss(content);
    std::string line;
    std::string answer;
    bool past_menu = false;

    while (std::getline(iss, line)) {
        line = normalize_pty_line(line);

        if (line.find("[ Prompt:") != std::string::npos ||
            line.find("Exiting...") != std::string::npos ||
            line.find("Aborted") != std::string::npos ||
            line.find("Script done on") != std::string::npos) {
            break;
        }

        if (line.find("/glob") != std::string::npos) {
            past_menu = true;
            continue;
        }

        if (!past_menu) continue;
        if (is_banner_or_meta_line(line)) continue;

        if (line.find("Eres Jarvis-son") != std::string::npos) {
            size_t u_pos = line.find(user_text);
            if (u_pos != std::string::npos) {
                std::string tail = line.substr(u_pos + user_text.size());
                if (!tail.empty()) answer += tail + " ";
            }
            continue;
        }

        if (line == ">") continue;
        answer += line + " ";
    }

    std::string cleaned = clean_for_tts(answer);
    if (cleaned.empty()) {
        std::cerr << "[Error Qwen] No se pudo extraer una respuesta limpia.\n";
    }
    return cleaned;
}

void speak_text(const std::string& response_text) {
    if (response_text.empty()) return;
    std::cout << "[Asistente]: " << response_text << "\n" << std::flush;

    std::string cmd =
        "PIPER_VOICE_PATH=\"" + PIPER_VOICE_DIR + "\" "
        "\"" + PIPER_BIN + "\" -m " + PIPER_VOICE_ID + " -p";

    FILE* pipe = popen(cmd.c_str(), "w");
    if (!pipe) {
        std::cerr << "[Error TTS] No se pudo abrir tubería hacia Piper.\n";
        return;
    }

    std::string to_speak = response_text + "\n";
    size_t written = fwrite(to_speak.c_str(), 1, to_speak.size(), pipe);
    if (written != to_speak.size()) {
        std::cerr << "[Error TTS] No se escribió todo el texto a Piper.\n";
    }

    int status = pclose(pipe);
    if (status != 0) {
        std::cerr << "[Error TTS] Piper devolvió código: " << status << "\n";
    }
}

int main(int argc, char* argv[]) {
    int seconds = 10;
    if (argc > 1) {
        try {
            int parsed = std::stoi(argv[1]);
            if (parsed > 0 && parsed <= 30) seconds = parsed;
        } catch (...) {
        }
    }

    std::cout << "=== Jarvis-son (Termux C++) ===\n";
    std::cout << "Presiona ENTER para hablar, o escribe 'salir' + ENTER para terminar.\n";

    std::string line;
    while (true) {
        std::cout << "\n> Presiona ENTER para grabar... " << std::flush;
        if (!std::getline(std::cin, line)) break;
        if (line == "salir" || line == "exit") break;

        if (!record_audio(seconds)) {
            continue;
        }

        std::string user_text = transcribe_audio();
        if (user_text.empty()) {
            std::cout << "[Whisper] No se detectó voz clara.\n";
            continue;
        }
        std::cout << "[Tú]: " << user_text << "\n";

        if (user_text.find("salir") != std::string::npos || user_text.find("Salir") != std::string::npos) {
            speak_text("Hasta luego.");
            break;
        }

        std::string reply = ask_llm(user_text);
        if (reply.empty()) {
            speak_text("No pude generar una respuesta.");
            continue;
        }

        speak_text(reply);
    }

    return 0;
}
