from __future__ import annotations

from typing import Any

from mcp.server.mcpserver import MCPServer

from unrealmcp.protocol import messages
from unrealmcp.tools._common import unwrap as _unwrap
from unrealmcp.transport.editor_client import EditorClient


def register(mcp: MCPServer, client: EditorClient) -> None:
    @mcp.tool()
    def audio_import(
        file: str,
        path: str,
        replace: bool = False,
        save: bool = True,
        looping: bool | None = None,
        compression_quality: int | None = None,
        timeout: float = 180.0,
    ) -> dict[str, Any]:
        """Import one .wav as a SoundWave.

        file: existing .wav source file.
        path: destination asset path such as /Game/Audio/SFX_Jump.
        replace: default false; an existing target returns AssetExists unless true.
        save: true writes the uasset and marks it for add.
        looping: optional; sets SoundWave looping.
        compression_quality: optional 0-100; sets the SoundWave compression quality.
        Returns imported paths, primary, class, created/replaced, source_file, and settings_applied.
        Errors: UnsupportedFile, AssetExists, WrongClass, ImportFailed, CheckoutFailed, SaveFailed.
        """
        params: dict[str, Any] = {"file": file, "path": path, "replace": replace, "save": save}
        if looping is not None:
            params["looping"] = looping
        if compression_quality is not None:
            params["compression_quality"] = compression_quality
        return _unwrap(client.call(messages.AUDIO_IMPORT, params, timeout=timeout))

    @mcp.tool()
    def audio_get_info(path: str, max_nodes: int = 200) -> dict[str, Any]:
        """Get one audio asset: SoundWave, SoundCue, SoundClass, or a related audio asset.

        path must be exact. Supports SoundWave, SoundCue, SoundClass, SoundAttenuation,
        SoundSubmix, SoundConcurrency, SoundMix, ReverbEffect, DialogueWave, and DialogueVoice.
        Every result has name, path, class, native_class, and the reflected properties object.
        SoundBase assets (SoundWave, SoundCue) also have duration, sound_class, attenuation,
        submix, concurrency, and debug.
        A SoundWave adds sample_rate, num_channels, looping, streaming, procedural,
        compression_quality, and raw_pcm_bytes.
        A SoundCue adds volume_multiplier, pitch_multiplier, prime_on_load, first_node, and its
        node graph as nodes [{name, class, depth, sound_wave}]; max_nodes bounds that list
        (default 200) and nodes_total/nodes_truncated describe the full graph.
        A SoundClass adds parent_class. SoundAttenuation, SoundSubmix, SoundConcurrency, SoundMix,
        ReverbEffect, DialogueWave, and DialogueVoice rely on the properties object.
        Errors: AssetNotFound, NotSoundAsset.
        """
        return _unwrap(
            client.call(messages.AUDIO_GET_INFO, {"path": path, "max_nodes": max_nodes})
        )
