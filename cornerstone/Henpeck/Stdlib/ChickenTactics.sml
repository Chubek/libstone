(* Reusable tactic plans. All proof steps are replayed by Henpeck. *)

fun thenSteps tactics = List.foldr Henpeck.thenAll Henpeck.noop tactics

fun firstSolved tactics =
    List.foldr
        (fn (tactic, rest) => Henpeck.first (Henpeck.complete tactic, rest))
        (Henpeck.complete Henpeck.noop)
        tactics

fun introduceUpTo count =
    Henpeck.repeat
        (count, Henpeck.first (Henpeck.introForall,
                    Henpeck.first (Henpeck.intro, Henpeck.noop)))

(* A recipe can use its caller's own vocabulary for atomic tactics. *)
datatype 'a proofRecipe =
      Step of 'a
    | Steps of 'a proofRecipe list
    | Alternatives of 'a proofRecipe list
    | SplitWith of 'a proofRecipe * 'a proofRecipe
    | CasesWith of 'a proofRecipe * 'a proofRecipe

val rec compileRecipe = fn atom =>
    fn Step step => atom step
     | Steps recipes => thenSteps (List.map (compileRecipe atom) recipes)
     | Alternatives recipes => firstSolved (List.map (compileRecipe atom) recipes)
     | SplitWith (lhs, rhs) =>
        Henpeck.thenPair (Henpeck.split, compileRecipe atom lhs, compileRecipe atom rhs)
     | CasesWith (lhs, rhs) =>
        Henpeck.cases (compileRecipe atom lhs, compileRecipe atom rhs)

(* Bound the nesting of conjunctions. The same plan is applied to both
   children; the emitted plan grows linearly with the requested depth. *)
fun splitSearch depth finish =
    if depth <= 0 then Henpeck.complete finish
    else firstSolved [finish, Henpeck.thenAll (Henpeck.split, splitSearch (depth - 1) finish)]

val useLeft = thenSteps [Henpeck.left, Henpeck.assumption]
val useRight = thenSteps [Henpeck.right, Henpeck.assumption]
val closeLeaf = firstSolved [Henpeck.assumption, Henpeck.refl, useLeft, useRight]
val structural = splitSearch 4 closeLeaf

val main =
    compileRecipe (fn tactic => tactic)
        (Steps [Step (introduceUpTo 8),
                Alternatives [Step closeLeaf,
                              SplitWith (Step useLeft, Step useRight),
                              Step structural,
                              CasesWith (Step structural, Step structural)]])
