# Skemata: Data Exchange Format Logistics

Skemata is a framework that offers an API and several DSLs for handing Data Exchange Formats (DXFs). It is a very extensible software with a proper public SDK, an the capability to implement extensions using CCAMR and Xtl - each offering their own library for extension scripts. 

There are two *archtypical* subsets of DXFs. Textual DXFs, and binary DXFs. Each of these could be *schema-based* or *schema-free*, or *schema-optinal*.

To get the semantics of DXFs in place, we break down their verbiage into several layers:

- Data Model: whether it represents the data as lists, maps, graphs, product types, sum types, scalars, etc.
- Schema: the *description* and *definition* of Data Model fields. Range, length, characterset, pattern, type, etc.
- Serialization/Marshaling: how to convert the DXF into a format that the *Recipient* (for example, a language reading a JSON config file) can understand.
- Deserialization/Unmarshaling: synthesizing, generating or manually writing the data into a *Sink* in its proper format.
- Codec: a "Serde", a serializer/deserializer pair.
- Validator: an external tool that *Validates* the serialized data against an *Wire Format*.
- Wire Format: when the DXF is exchanged between two hosts, this defines the proper, *byte-level representation* -- the "Schema Key".
- Payload: the data being carried.
- Envelope: a logical wrapper containing the payload and metadata associated with it.
- Frame: a boundd physical unit in transport (e.g. a Datagram or a Segment).
- Protocol: the rules governing exchange of data.
- Container: a storage of many frames being transported.
- IDL: an *Interface Definition Language* describing types, messages or interfaces independent of their encoding.
- Binding: a mapping between those abstract types and the encoding.

These fourteen aspects are the foundations for DX-A: Skemata's "Data Exchange Algebra". We use this algebra to implement SkML, a DSL with which we implement the semantics (and in case of textual DXFs, syntax) of data exchange formats. Using SkML, Skemata's highly extensible core engine will know how to carry on operations we specify for it.

The Skemata core engine does not specify *any* operations on its own. Rather, we bootstrap `corenrstone/Extens1bl` to provide us with means to use Lua, Tcl, Ruby, etc (not the canonical versions, Headstone versions) as extensions languages for Skemata's core engine. We can also use its public SDK.

Skemata offers `stdspec/*.skml`, a collection of SkML spec files. The core engine looks at the list of colon-separated directories in `$SKML_STD_PATH` for SkML files. This path can be passed via the CLI as well. The core engine looks at `$SKEMATA_EXTN1_PATH` for Extens1bl-compatible extensions, but shared libraries produced using the SDK must be put in `$SKEMATA_PLUGINS_PATH`. Skemata uses `tourchstone/pluggman` for managing its plugins, and their IDL.
