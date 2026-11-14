import { createMobInfoClient } from './mob_info_client.js';
import { sendBytes } from './net_outbound.js';
import { state } from './app_context.js';

export const mobInfo = createMobInfoClient({ send: bytes => state.authenticated && sendBytes(bytes) });
