import av from "./index.cjs";

export const {
  AudioDecoder,
  AudioEncoder,
  AudioConverter,
  probe,
  loadAudio,
  saveAudio,
  convertAudio,
  transcodeAudio,
  extractAudio,
  replaceAudio,
  appendAudio,
  capabilities,
} = av;
export default av;
