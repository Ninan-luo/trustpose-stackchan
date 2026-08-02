import asyncio
import io
import logging

import numpy as np
import soundfile as sf
from aiavatar.sts.tts.base import SpeechSynthesizer
from kokoro import KPipeline

logger = logging.getLogger(__name__)


class LocalKokoroSpeechSynthesizer(SpeechSynthesizer):
    """Run Kokoro English text-to-speech locally and return WAV audio."""

    def __init__(
        self,
        *,
        lang_code: str = "a",
        voice: str = "af_heart",
        speed: float = 1.0,
        sample_rate: int = 24000,
        **kwargs,
    ):
        super().__init__(**kwargs)
        self.lang_code = lang_code
        self.voice = voice
        self.speed = speed
        self.sample_rate = sample_rate
        self._pipeline = None
        self._synthesis_lock = asyncio.Lock()

    def _get_pipeline(self) -> KPipeline:
        if self._pipeline is None:
            logger.info("Loading local Kokoro English voice: %s", self.voice)
            self._pipeline = KPipeline(lang_code=self.lang_code)
        return self._pipeline

    def _synthesize_sync(self, text: str) -> bytes:
        audio_parts = []
        for _, _, audio in self._get_pipeline()(
            text,
            voice=self.voice,
            speed=self.speed,
        ):
            if hasattr(audio, "detach"):
                audio = audio.detach().cpu().numpy()
            audio_parts.append(np.asarray(audio, dtype=np.float32))

        if not audio_parts:
            return bytes()

        output = io.BytesIO()
        sf.write(
            output,
            np.concatenate(audio_parts),
            self.sample_rate,
            format="WAV",
            subtype="PCM_16",
        )
        return output.getvalue()

    async def synthesize(
        self,
        text: str,
        style_info: dict = None,
        language: str = None,
    ) -> bytes:
        if not text or not text.strip():
            return bytes()

        processed_text = await self.preprocess(text, style_info, language)
        cache_key = self.make_cache_key(
            url=f"kokoro://{self.lang_code}/{self.voice}/{self.speed}",
            data=processed_text.encode("utf-8"),
        )
        if cached := await self.read_cache(cache_key):
            return cached

        logger.info("Speech synthesize: %s", processed_text)
        async with self._synthesis_lock:
            result = await asyncio.to_thread(self._synthesize_sync, processed_text)
        await self.write_cache(cache_key, result)
        return result

    def get_config(self) -> dict:
        return {
            **super().get_config(),
            "lang_code": self.lang_code,
            "voice": self.voice,
            "speed": self.speed,
        }
