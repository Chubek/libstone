export interface TargetInfo {
  name: string;
  enabled: boolean;
}

export interface BindingCatalog {
  version(): string;
  targetCount(): number;
  targetAt(index: number): TargetInfo;
  acceptsSignature(signature: Uint8Array): boolean;
}
