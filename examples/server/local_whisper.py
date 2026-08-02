import asyncio
import logging
import os
import shutil
import tempfile
from pathlib import Path

from aiavatar.sts.stt import SpeechRecognizer


logger = logging.getLogger(__name__)


class WhisperCppSpeechRecognizer(SpeechRecognizer):
    """Run multilingual speech recognition locally with whisper.cpp."""

    def __init__(
        self,
        model_path: str,
        *,
        executable: str = "whisper-cli",
        language: str = "ja",
        sample_rate: int = 16000,
        min_data_length: int = 4096,
        threads: int = 8,
        debug: bool = False,
    ):
        super().__init__(language=language, debug=debug)
        self.model_path = Path(model_path).expanduser().resolve()
        self.executable = shutil.which(executable) or executable
        self.sample_rate = sample_rate
        self.min_data_length = min_data_length
        self.threads = threads

        if not self.model_path.is_file():
            raise FileNotFoundError(
                f"Whisper model not found: {self.model_path}. "
                "Download ggml-small.bin before starting the server."
            )

    def get_config(self) -> dict:
        config = super().get_config()
        config.update(
            {
                "model_path": str(self.model_path),
                "sample_rate": self.sample_rate,
                "threads": self.threads,
            }
        )
        return config

    async def transcribe(self, data: bytes) -> str | None:
        if len(data) < self.min_data_length:
            if self.debug:
                logger.info("Audio is too short for transcription: %d bytes", len(data))
            return None

        with tempfile.TemporaryDirectory(prefix="stackchan-whisper-") as temp_dir:
            temp_path = Path(temp_dir)
            audio_path = temp_path / "voice.wav"
            output_path = temp_path / "transcript"

            with audio_path.open("wb") as audio_file:
                audio_file.write(self.to_wave_file(data, self.sample_rate).getvalue())

            env = os.environ.copy()
            env.setdefault("GGML_METAL_PATH_RESOURCES", "/opt/homebrew/share/whisper-cpp")
            process = await asyncio.create_subprocess_exec(
                self.executable,
                "--model",
                str(self.model_path),
                "--file",
                str(audio_path),
                "--language",
                self.language.split("-")[0],
                "--threads",
                str(self.threads),
                "--output-txt",
                "--output-file",
                str(output_path),
                "--no-timestamps",
                "--no-prints",
                stdout=asyncio.subprocess.PIPE,
                stderr=asyncio.subprocess.PIPE,
                env=env,
            )
            stdout, stderr = await process.communicate()

            if process.returncode != 0:
                logger.error(
                    "whisper.cpp failed with exit code %d: %s",
                    process.returncode,
                    stderr.decode(errors="replace").strip(),
                )
                return None

            transcript_path = output_path.with_suffix(".txt")
            if transcript_path.is_file():
                text = transcript_path.read_text(encoding="utf-8").strip()
            else:
                text = stdout.decode(errors="replace").strip()

            if self.debug:
                logger.info("Recognized locally: %s", text)
            return text or None
