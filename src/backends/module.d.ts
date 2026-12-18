export enum Target {
    C = "c", TextIr = "ir", Js = "js", Wat = "wat", MacArm64 = "mac-arm64", MacObject = "mac-object", BackendIr = "backend-ir"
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

export interface LoweredFunction {
    readonly name: string;
    readonly link: string;
    readonly exported: boolean;
    readonly external: boolean;
    readonly parameters: readonly string[];
    readonly result: string;
    readonly entry?: StepId;
    readonly values: ReadonlyMap<ValueId, Value>;
    readonly steps: ReadonlyMap<StepId, Step>;
}

export interface LoweredModule {
    readonly version: 1;
    readonly functions: ReadonlyMap<FunctionId, LoweredFunction>;
    readonly names: ReadonlyMap<string, FunctionId>;
    readonly types: ReadonlyMap<string, string>;
    readonly tags: ReadonlyMap<string, number>;
}

export interface Backend {
    readonly version: 1;
    readonly target: string;
    readonly operations: ReadonlySet<string>;
    emit(module: LoweredModule): string;
}

export function emitModule(text: string, backend: Backend): string;
