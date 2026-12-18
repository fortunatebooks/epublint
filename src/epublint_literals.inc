/* Included at the top of the bundled decoder's fast loop. A deflated JPEG
 * or video often contains runs of single, eight-bit Huffman codes. Look up
 * four independent candidates while the next bytes are still in registers.
 * A length, a pair or any other width leaves the original decoder in charge.
 * Never commit a partial group.
 *
 * The final lookup starts at bit 24 and can inspect the full table width.
 * Consume only 32 bits, write four bytes and refill once before the normal
 * loop boundary check. All three fit the original fast-loop bounds. */
{
    const u32 mask = HUFFDEC_LITERAL | HUFFDEC_DOUBLE_LITERAL | (BITBUF_NBITS - 1);
    const u32 single = HUFFDEC_LITERAL | 8u;
    if (CAN_CONSUME(32) && CAN_CONSUME_AND_THEN_PRELOAD(24, LITLEN_TABLEBITS) && d->window &&
        d->window->mostly_literals && (entry & mask) == single) {
        const u64 bits = bitbuf;
        const u32 second = d->u.litlen_decode_table[(u32)(bits >> 8) & litlen_tablemask];
        const u32 third = d->u.litlen_decode_table[(u32)(bits >> 16) & litlen_tablemask];
        const u32 fourth = d->u.litlen_decode_table[(u32)(bits >> 24) & litlen_tablemask];
        if ((((second ^ single) | (third ^ single) | (fourth ^ single)) & mask) == 0) {
            out_next[0] = (u8)(entry >> HUFFDEC_LITERAL1_SHIFT);
            out_next[1] = (u8)(second >> HUFFDEC_LITERAL1_SHIFT);
            out_next[2] = (u8)(third >> HUFFDEC_LITERAL1_SHIFT);
            out_next[3] = (u8)(fourth >> HUFFDEC_LITERAL1_SHIFT);
            out_next += 4;
            bitsleft -= 32;
            bitbuf = (bitbuf_t)(bits >> 32);
            REFILL_BITS_IN_FASTLOOP();
            entry = d->u.litlen_decode_table[(u32)bitbuf & litlen_tablemask];
            continue;
        }
    }
}
