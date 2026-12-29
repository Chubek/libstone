(* Filters transform presentation text, not the checked proof. *)

fun preview width text =
    if width <= 0 then ""
    else if String.size text <= width then text
    else String.substring (text, 0, width - 1) ^ "\u2026"

val proofPreview = preview 80

fun markdownBlock text =
    let
        fun chooseFence fence =
            if String.isSubstring fence text then chooseFence (fence ^ fence)
            else fence
        val fence = chooseFence "```"
        val finalNewline = if text = "" orelse String.isSuffix "\n" text then "" else "\n"
    in
        String.concat [fence, "\n", text, finalNewline, fence, "\n"]
    end

fun main text = "## Proof\n\n" ^ markdownBlock text
