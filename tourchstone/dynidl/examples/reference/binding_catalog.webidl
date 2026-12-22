dictionary TargetInfo {
  required DOMString name;
  required boolean enabled;
};

interface BindingCatalog {
  DOMString version();
  unsigned long targetCount();
  TargetInfo targetAt(unsigned long index);
  boolean acceptsSignature(Uint8Array signature);
};
