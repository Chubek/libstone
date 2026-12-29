(* Pure collections for ChickenML. Prepend this file to client declarations;
   the client supplies an entry such as:
       val main = optionGetOrElse 0 (assocLookup "count" [("count", 3)])
   The datatypes and functions are top-level names. Calls use ChickenML's
   ordinary fuel and depth limits. ''k denotes an equality-constrained key. *)

datatype 'a option = None | Some of 'a
datatype ('a, 'e) result = Ok of 'a | Err of 'e

(* optionMap : ('a -> 'b) -> 'a option -> 'b option *)
fun optionMap f (Some x) = Some (f x)
  | optionMap _ None = None

(* optionBind : ('a -> 'b option) -> 'a option -> 'b option *)
fun optionBind f (Some x) = f x
  | optionBind _ None = None

(* optionGetOrElse : 'a -> 'a option -> 'a
   Like any ChickenML argument, the default is evaluated before the call. *)
fun optionGetOrElse _ (Some x) = x
  | optionGetOrElse fallback None = fallback

(* resultMap : ('a -> 'b) -> ('a, 'e) result -> ('b, 'e) result *)
fun resultMap f (Ok x) = Ok (f x)
  | resultMap _ (Err error) = Err error

(* resultMapError : ('e -> 'f) -> ('a, 'e) result -> ('a, 'f) result *)
fun resultMapError _ (Ok x) = Ok x
  | resultMapError f (Err error) = Err (f error)

(* resultBind : ('a -> ('b, 'e) result) -> ('a, 'e) result -> ('b, 'e) result *)
fun resultBind f (Ok x) = f x
  | resultBind _ (Err error) = Err error

(* findMap : ('a -> 'b option) -> 'a list -> 'b option
   Return the first Some, without calling f on later elements. *)
fun findMap _ [] = None
  | findMap f (x :: rest) =
    case f x of
        None => findMap f rest
      | Some value => Some value

(* filterMap : ('a -> 'b option) -> 'a list -> 'b list
   Keep the payload of each Some in input order. *)
fun filterMap f xs =
    List.rev (List.foldl
        (fn (x, kept) =>
            case f x of
                None => kept
              | Some value => value :: kept)
        [] xs)

(* partition : ('a -> bool) -> 'a list -> 'a list * 'a list
   Return matches and nonmatches, preserving order in both lists. *)
fun partition predicate xs =
    let
        val (yes, no) = List.foldl
            (fn (x, (yes, no)) =>
                if predicate x then (x :: yes, no) else (yes, x :: no))
            ([], []) xs
    in
        (List.rev yes, List.rev no)
    end

(* traverseResult : ('a -> ('b, 'e) result) -> 'a list -> ('b list, 'e) result
   Apply f left to right, return the first error, and stop visiting elements. *)
fun traverseResult f xs =
    let
        fun visit kept [] = Ok (List.rev kept)
          | visit kept (x :: rest) =
            case f x of
                Ok value => visit (value :: kept) rest
              | Err error => Err error
    in
        visit [] xs
    end

(* assocLookup : ''k -> (''k * 'v) list -> 'v option
   The first binding for the key wins. *)
fun assocLookup key entries =
    findMap (fn (candidate, value) =>
        if candidate = key then Some value else None) entries

(* assocRemove : ''k -> (''k * 'v) list -> (''k * 'v) list
   Remove every binding for the key; leave other bindings in input order. *)
fun assocRemove key entries =
    List.filter (fn (candidate, _) => candidate <> key) entries

(* assocPut : ''k -> 'v -> (''k * 'v) list -> (''k * 'v) list
   Replace the first matching binding, dropping later copies of that key.
   If the key is absent, append the new binding. Other bindings keep order. *)
fun assocPut key value entries =
    let
        fun insert prefix [] = List.rev prefix @ [(key, value)]
          | insert prefix ((candidate, old) :: rest) =
            if candidate = key
            then List.rev prefix @ ((key, value) :: assocRemove key rest)
            else insert ((candidate, old) :: prefix) rest
    in
        insert [] entries
    end

(* stableDistinctBy : ('a -> ''k) -> 'a list -> 'a list
   Keep the first element for each key. Project each key once. Like the
   association-list operations, this uses linear scans (quadratic worst case
   for deduplication) and is intended for small collections. *)
fun stableDistinctBy keyOf xs =
    let
        fun remember (x, (seen, kept)) =
            let val key = keyOf x in
                case assocLookup key seen of
                    None => ((key, ()) :: seen, x :: kept)
                  | Some _ => (seen, kept)
            end
        val (_, kept) = List.foldl remember ([], []) xs
    in
        List.rev kept
    end
