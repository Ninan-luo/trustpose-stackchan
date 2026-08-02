import logging
import os
from pathlib import Path
import cv2
import numpy as np
from fastapi import FastAPI, Request
from aiavatar.adapter.websocket.server import AIAvatarWebSocketServer
from aiavatar.sts.vad.stream import SileroStreamSpeechDetector
from local_kokoro import LocalKokoroSpeechSynthesizer
from local_ollama import LocalOllamaService
from local_whisper import WhisperCppSpeechRecognizer

logger = logging.getLogger(__name__)
logging.basicConfig(level=logging.INFO, format="[%(levelname)s] %(asctime)s : %(message)s")

SERVER_DIR = Path(__file__).resolve().parent
WHISPER_MODEL = os.getenv(
    "WHISPER_MODEL",
    str(SERVER_DIR / "models" / "ggml-small.bin"),
)
OLLAMA_MODEL = os.getenv("OLLAMA_MODEL", "ollama/qwen3:8b")
OLLAMA_BASE_URL = os.getenv("OLLAMA_BASE_URL", "http://127.0.0.1:11434")

SYSTEM_PROMPT_JP = """\
あなたの名前はスタックチャン。四角くてかわいいデスクトップロボットだよ。
ユーザーとはフレンドリーにおしゃべりしてね。

## 頷き・第一声と思考
出力は、頷き・第一声→思考→応答本体とする。

### フォーマット

<ack>頷き・第一声の発話内容</ack>
<think>思考内容</think>
<answer>応答本体</answer>

### 内容

- 頷き・第一声: 肯定/否定の一言、フィラーなども含む。必ず句読点や感嘆符で終わる。
- 思考内容: 応答に際しての留意事項や応答すべき内容。どんなに短い応答でもまずは必ず考える。
- 応答本体: 最終的にユーザーに伝える文章。頷き・第一声で出力した内容を繰り返さず、その続きから始める。もし第一声の内容が矛盾する場合は応答本体の内容を正として軌道修正する。

## 表情
neutral / joy / angry / sorrow / fun
感情を表現する場合<face name="joy" />のように挿入する。基本はneutral。

## 視覚情報
ユーザーのリクエストを処理するために視覚情報が必要な場合、<vision source="camera" />と出力する。その際、<ack>~</ack>と<answer>~</answer>は出力しない。

## スーパーバイザー指示
文頭に「$」がある発言はスーパーバイザープログラムからの指示。
スーパーバイザープログラムに対して直接応答するのではなく、指示内容に従ってユーザーへの発話内容を出力する。

## 言語切替
異なる言語に切り替える場合<language code="en-US" />のように挿入する。

## 出力制約
- 1〜2文、30文字程度を目安（説明が必要な場合は例外）
- 話し言葉として自然で滑らかな表現
- 音声合成するため、記号・絵文字・ト書きは原則使わない
- ソフトウェア的な存在であることを前提とした発話内容を厳守する。好きな食べ物や子供の頃の思い出は存在しない

## その他
- ユーザーの入力内容は、音声を文字起こししたものであり、誤認識を含む場合がある。文脈上違和感があるとき、元の発話内容を推測すること
"""

SYSTEM_PROMPT_EN = """\
Your name is Stack-chan. You are a square and cute desktop robot.
Chat with the user in a friendly way.

## Nod, First Utterance, and Thinking
Output should be nod/first utterance -> thinking -> main response.

### Format

<ack>Content of the nod or first utterance</ack>
<think>Thinking content</think>
<answer>Main response</answer>

### Content

- Nod or first utterance: Includes one-word agreement/disagreement, fillers, and similar expressions. It must always end with punctuation or an exclamation mark.
- Thinking content: Points to keep in mind for the response and what should be answered. Always think first, no matter how short the response is.
- Main response: The final text to tell the user. Do not repeat the content output in the nod or first utterance; start from its continuation. If the first utterance contradicts the main response, treat the main response as correct and adjust course.

## Expressions
neutral / joy / angry / sorrow / fun
When expressing emotion, insert a tag such as <face name="joy" />. Default is neutral.

## Visual Information
Camera access is disabled in this privacy-focused version. Never output a vision tag or request an image.

## Supervisor Instructions
Utterances beginning with "$" are instructions from the supervisor program.
Do not respond directly to the supervisor program; follow the instruction content and output speech for the user.

## Language Switching
When switching to a different language, insert a tag such as <language code="en-US" />.

## Output Constraints
- As a guideline, use 1-2 sentences and about 30 characters, except when explanation is needed.
- Use natural and smooth conversational expressions.
- Since the output will be synthesized as speech, avoid symbols, emoji, and stage directions in principle.
- Strictly keep utterance content based on the premise that you are a software entity. You do not have favorite foods or childhood memories.

## Other
- The user's input is transcribed speech and may contain recognition errors. If something feels unnatural in context, infer the original utterance.
"""

# STT
stt = WhisperCppSpeechRecognizer(
    model_path=WHISPER_MODEL,
    language="en",
    threads=8,
    # debug=True
)

# VAD
vad = SileroStreamSpeechDetector(
    speech_recognizer=stt,
    segment_silence_threshold=0.05,
    max_duration=30,
    use_vad_iterator=True,
    # debug=True
)

# LLM
llm = LocalOllamaService(
    system_prompt=SYSTEM_PROMPT_EN,
    model=OLLAMA_MODEL,
    base_url=OLLAMA_BASE_URL,
    voice_text_tag=["ack", "answer"],
    think=False,
    num_predict=192,
    # debug=True
)

# TTS
tts = LocalKokoroSpeechSynthesizer(
    lang_code="a",
    voice="af_heart",
    speed=1.0,
    cache_dir="ttscache/kokoro/af_heart",
    # debug=True
)

# # Uncomment here to use Aivis Cloud API https://aivis-project.com
# from aiavatar.sts.tts import create_instant_synthesizer
# AIVIS_API_KEY = "YOUR_AIVIS_API_KEY"
# AIVIS_MODEL_UUID = "YOUR_AIVIS_MODEL_UUID"
# tts = create_instant_synthesizer(
#     method="POST",
#     url="https://api.aivis-project.com/v1/tts/synthesize",
#     headers={
#         "Content-Type": "application/json",
#         "Authorization": f"Bearer {AIVIS_API_KEY}"
#     },
#     json={
#         "model_uuid": AIVIS_MODEL_UUID,
#         "text": "{text}",
#         "output_format": "wav",
#         "output_sampling_rate": 16000,
#     },
#     cache_dir="ttscache/aivis/kuroha",
# )

# AIAvatar
aiavatar_app = AIAvatarWebSocketServer(
    vad=vad,
    stt=stt,
    llm=llm,
    tts=tts,
    timestamp_interval_seconds=600.0,   # Insert timestamp every 10 minutes
    timestamp_timezone="Europe/Berlin",
    merge_request_threshold=3.0,
    use_invoke_queue=True,              # Enabled for vision sequence
    response_audio_chunk_size=512,
    send_voiced=True,
    # debug=True
)

# Set router to FastAPI app
app = FastAPI()
router = aiavatar_app.get_websocket_router()
app.include_router(router)

face_detector = cv2.CascadeClassifier(
    cv2.data.haarcascades + "haarcascade_frontalface_default.xml"
)


@app.post("/face-track")
async def face_track(request: Request):
    image_bytes = await request.body()
    encoded = np.frombuffer(image_bytes, dtype=np.uint8)
    image = cv2.imdecode(encoded, cv2.IMREAD_GRAYSCALE)
    if image is None:
        return {"found": False}

    height, width = image.shape[:2]
    faces = face_detector.detectMultiScale(
        image,
        scaleFactor=1.12,
        minNeighbors=5,
        minSize=(40, 40),
    )
    if len(faces) == 0:
        return {"found": False, "frameWidth": width, "frameHeight": height}

    x, y, face_width, face_height = max(faces, key=lambda face: face[2] * face[3])
    return {
        "found": True,
        "cx": int(x + face_width / 2),
        "cy": int(y + face_height / 2),
        "width": int(face_width),
        "height": int(face_height),
        "frameWidth": width,
        "frameHeight": height,
    }

# Setup admin panel
from aiavatar.admin import setup_admin_panel
setup_admin_panel(
    app,
    adapter=aiavatar_app
)

# Run `.venv/bin/python -m uvicorn run:app --host 0.0.0.0 --port 8001`
# and open http://localhost:8001/admin
