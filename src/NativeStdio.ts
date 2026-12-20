import { TurboModuleRegistry } from 'react-native';
import type { TurboModule, CodegenTypes } from 'react-native';

export type IdAndBytes = { id: number, bytes: string /* base64 */ };
export type IdAndCode = { id: number, code: number };
export type IdAndError = { id: number; message: string };

export interface Spec extends TurboModule {
	startProcess(id: number, command: string, args: string[], cwd: string, env: string): Promise<void>;
	writeStdin(id: number, bytes: string): Promise<void>;
	closeStdin(id: number): Promise<void>;
	killProcess(id: number): Promise<void>;

	readonly onStdout: CodegenTypes.EventEmitter<IdAndBytes>;
	readonly onStderr: CodegenTypes.EventEmitter<IdAndBytes>;
	readonly onExit: CodegenTypes.EventEmitter<IdAndCode>;
	readonly onError: CodegenTypes.EventEmitter<IdAndError>;
}

export default TurboModuleRegistry.getEnforcing<Spec>('RNStdio');
