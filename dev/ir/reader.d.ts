export enum Target {
    C = "c", TextIr = "ir", Js = "js", Wat = "wat", Wgsl = "wgsl", MacArm64 = "mac-arm64", MacObject = "mac-object", BackendIr = "backend-ir"
}

export type ValueId = `v${number}`;
export type FunctionId = `f${number}`;
export type StepId = `s${number}`;

export interface Value {
    readonly type: string;
    readonly operation: string;
    readonly opcode: string;
    readonly plan: readonly string[];
}

export interface Step {
    readonly operation: string;
    readonly opcode: string;
    readonly arms: ReadonlyMap<string, { binding?: string, type?: string, result: ValueId }>;
}

export interface DecodedFunction {
    readonly name: string;
    readonly link?: string;
    readonly exported: boolean;
    readonly external: boolean;
    readonly parameters: readonly string[];
    readonly result: string;
    readonly entry?: StepId;
    readonly values: ReadonlyMap<ValueId, Value>;
    readonly steps: ReadonlyMap<StepId, Step>;
}

export interface LoweredFunction extends DecodedFunction {
    readonly link: string;
}

export interface DecodedModule {
    readonly version?: number;
    readonly constants: ReadonlyMap<string, Uint8Array>;
    readonly functions: ReadonlyMap<FunctionId, DecodedFunction>;
    readonly names: ReadonlyMap<string, FunctionId>;
    readonly types: ReadonlyMap<string, string>;
    readonly tags: ReadonlyMap<string, number>;
}

export interface LoweredModule extends DecodedModule {
    readonly version: 2;
    readonly functions: ReadonlyMap<FunctionId, LoweredFunction>;
}

export interface Backend {
    readonly version: 2;
    readonly target: string;
    readonly operations: ReadonlySet<string>;
    emit(module: LoweredModule): string;
}

export function readModule(text: string): DecodedModule;
export function emitModule(text: string, backend: Backend): string;
