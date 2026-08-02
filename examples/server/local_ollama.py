from aiavatar.sts.llm.litellm import LiteLLMService


class LocalOllamaService(LiteLLMService):
    """Ollama service tuned for low-latency embodied conversation."""

    def __init__(self, *args, think: bool = False, num_predict: int = 192, **kwargs):
        super().__init__(*args, **kwargs)
        self.think = think
        self.num_predict = num_predict

    async def get_llm_stream_response(
        self,
        *args,
        inline_llm_params=None,
        **kwargs,
    ):
        request_params = {
            "think": self.think,
            "num_predict": self.num_predict,
        }
        if inline_llm_params:
            request_params.update(inline_llm_params)

        async for response in super().get_llm_stream_response(
            *args,
            inline_llm_params=request_params,
            **kwargs,
        ):
            yield response
