#!/bin/sh
set -eu

# Build the local recognizer and download the multilingual tiny model.
destination=${1:-build-voice}
mkdir -p "$destination"
destination=$(cd "$destination" && pwd)
source="$destination/whisper.cpp"
model="$destination/ggml-tiny.bin"

if [ ! -d "$source" ]; then
    git clone --depth 1 --branch v1.8.4 https://github.com/ggml-org/whisper.cpp.git "$source"
fi
if [ "$(git -C "$source" describe --tags --exact-match HEAD)" != "v1.8.4" ]; then
    echo "Expected whisper.cpp v1.8.4 in $source. Choose a different destination." >&2
    exit 1
fi
cmake -S "$source" -B "$source/build" -DCMAKE_BUILD_TYPE=Release \
    -DWHISPER_BUILD_TESTS=OFF -DWHISPER_BUILD_EXAMPLES=ON -DWHISPER_BUILD_SERVER=OFF \
    -DGGML_METAL=OFF
cmake --build "$source/build" --target whisper-cli --parallel 4

if [ ! -s "$model" ]; then
    download=$(mktemp "$destination/ggml-tiny.XXXXXX")
    trap 'rm -f "$download"' EXIT
    curl --fail --location --retry 2 \
        https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-tiny.bin \
        --output "$download"
    mv "$download" "$model"
fi

printf '\nWhisper executable  %s\nWhisper model       %s\n' "$source/build/bin/whisper-cli" "$model"
