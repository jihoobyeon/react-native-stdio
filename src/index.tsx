import Stdio from './NativeStdio';

export async function startProcess(id: number, command: string, args: string[], cwd: string, env: string):
	Promise<void> {
	return Stdio.startProcess(id, command, args, cwd, env);
}
export async function writeStdin(id: number, bytes: string): Promise<void> {
	return Stdio.writeStdin(id, bytes);
}

export async function closeStdin(id: number): Promise<void> {
	return Stdio.closeStdin(id);
}

export async function killProcess(id: number): Promise<void> {
	return Stdio.killProcess(id);
}

type Handlers = {
	onStdout: (data: Uint8Array) => void;
	onStderr: (data: Uint8Array) => void;
	onExit: (code: number) => void;
	onError: (message: string) => void;
};

const handlers = new Map<number, Handlers>();
let nextId = 1;
let initialized = false;

function init() {
	if (initialized) return;
	initialized = true;
	Stdio.onStdout(({ id, bytes }) => handlers.get(id)?.onStdout(base64ToBytes(bytes)));
	Stdio.onStderr(({ id, bytes }) => handlers.get(id)?.onStderr(base64ToBytes(bytes)));
	Stdio.onExit(({ id, code }) => {
		handlers.get(id)?.onExit(code);
		handlers.delete(id);
	});
	Stdio.onError(({ id, message }) => handlers.get(id)?.onError(message));
}

export async function spawn(command: string, args: string[], cwd: string, env: Record<string, string>, h: Handlers):
	Promise<number> {
	init();
	const id = nextId++;
	handlers.set(id, h); // 시작 전에 먼저 등록해야 초기 출력을 놓치지 않아요
	try {
		await Stdio.startProcess(id, command, args, cwd, JSON.stringify(env));
	} catch (e) {
		handlers.delete(id);
		throw e;
	}
	return id;
}

const CHARS = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
const LOOKUP = new Uint8Array(256).fill(255);
for (let i = 0; i < CHARS.length; i++) LOOKUP[CHARS.charCodeAt(i)] = i;

export function base64ToBytes(b64: string): Uint8Array {
	let len = b64.length;
	while (len > 0 && b64.charCodeAt(len - 1) === 61) len--; // '=' 패딩 제거

	const out = new Uint8Array(Math.floor((len * 3) / 4));
	let buffer = 0;
	let bits = 0;
	let o = 0;

	for (let i = 0; i < len; i++) {
		const v = LOOKUP[b64.charCodeAt(i)];
		if (v === 255) continue; // @ts-ignore 줄바꿈 등 base64 문자가 아닌 것은 무시
		buffer = (buffer << 6) | v;
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			out[o++] = (buffer >> bits) & 0xff;
			buffer &= (1 << bits) - 1; // 오버플로 방지
		}
	}
	return o === out.length ? out : out.subarray(0, o);
}

export function bytesToBase64(bytes: Uint8Array): string {
	let out = '';
	let i = 0;
	for (; i + 2 < bytes.length; i += 3) { // @ts-ignore
		const n = (bytes[i] << 16) | (bytes[i + 1] << 8) | bytes[i + 2]; // @ts-ignore
		out += CHARS[(n >> 18) & 63] + CHARS[(n >> 12) & 63] + CHARS[(n >> 6) & 63] + CHARS[n & 63];
	}
	const rem = bytes.length - i;
	if (rem === 1) { // @ts-ignore
		const n = bytes[i] << 16; // @ts-ignore
		out += CHARS[(n >> 18) & 63] + CHARS[(n >> 12) & 63] + '==';
	} else if (rem === 2) { // @ts-ignore
		const n = (bytes[i] << 16) | (bytes[i + 1] << 8); // @ts-ignore
		out += CHARS[(n >> 18) & 63] + CHARS[(n >> 12) & 63] + CHARS[(n >> 6) & 63] + '=';
	}
	return out;
}
