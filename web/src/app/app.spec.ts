import { provideHttpClient } from '@angular/common/http';
import { HttpTestingController, provideHttpClientTesting } from '@angular/common/http/testing';
import { TestBed } from '@angular/core/testing';

import { App } from './app';
import { Order } from './orders.models';

const newOrder: Order = {
  id: 1,
  externalId: 'MP-1001',
  status: 'NEW',
  items: [{ sku: 'B-101', name: 'Букет «Нежность»', qty: 1 }],
  createdAt: '2026-12-03T10:00:00+00:00',
  updatedAt: '2026-12-03T10:00:00+00:00',
};

describe('App', () => {
  let http: HttpTestingController;

  beforeEach(async () => {
    await TestBed.configureTestingModule({
      imports: [App],
      providers: [provideHttpClient(), provideHttpClientTesting()],
    }).compileComponents();

    http = TestBed.inject(HttpTestingController);
  });

  afterEach(() => {
    http.verify();
  });

  it('renders the orders loaded from the API', async () => {
    const fixture = TestBed.createComponent(App);
    fixture.detectChanges();

    http.expectOne('/api/orders').flush({
      orders: [newOrder, { ...newOrder, id: 2, externalId: 'MP-1002', status: 'RELEASED' }],
    });

    await fixture.whenStable();
    fixture.detectChanges();

    const text = (fixture.nativeElement as HTMLElement).textContent ?? '';
    expect(text).toContain('Заказы магазина');
    expect(text).toContain('MP-1001');
    expect(text).toContain('MP-1002');
    expect(text).toContain('Новый');
    expect(text).toContain('Выдан');
    expect(text).toContain('Букет «Нежность»');
    expect(text).toContain('B-101');
  });

  it('shows an empty state when there are no orders', async () => {
    const fixture = TestBed.createComponent(App);
    fixture.detectChanges();

    http.expectOne('/api/orders').flush({ orders: [] });

    await fixture.whenStable();
    fixture.detectChanges();

    const text = (fixture.nativeElement as HTMLElement).textContent ?? '';
    expect(text).toContain('Заказов пока нет');
  });

  it('imports the selected file and reports a newly created order', async () => {
    const fixture = TestBed.createComponent(App);
    fixture.detectChanges();
    http.expectOne('/api/orders').flush({ orders: [] });
    fixture.detectChanges();

    const payload = JSON.stringify({ orders: [newOrder] });
    const file = new File([payload], 'marketplace-order.json', { type: 'application/json' });
    const input = fixture.nativeElement.querySelector('input[type="file"]') as HTMLInputElement;
    Object.defineProperty(input, 'files', { value: [file], configurable: true });

    input.dispatchEvent(new Event('change'));

    const post = await vi.waitFor(() => http.expectOne({ method: 'POST', url: '/api/import' }));
    expect(post.request.body).toBe(payload);
    post.flush({ created: ['MP-1001'], existing: [], orders: [newOrder] });

    const refresh = await vi.waitFor(() => http.expectOne('/api/orders'));
    refresh.flush({ orders: [newOrder] });

    await fixture.whenStable();
    fixture.detectChanges();

    const text = (fixture.nativeElement as HTMLElement).textContent ?? '';
    expect(text).toContain('Заказ создан: MP-1001.');
    expect(text).toContain('MP-1001');
  });

  it('reports an already imported order with its current status', async () => {
    const fixture = TestBed.createComponent(App);
    fixture.detectChanges();
    http.expectOne('/api/orders').flush({ orders: [] });
    fixture.detectChanges();

    const released: Order = { ...newOrder, status: 'RELEASED' };
    const file = new File(['{}'], 'marketplace-order.json', { type: 'application/json' });
    const input = fixture.nativeElement.querySelector('input[type="file"]') as HTMLInputElement;
    Object.defineProperty(input, 'files', { value: [file], configurable: true });

    input.dispatchEvent(new Event('change'));

    const post = await vi.waitFor(() => http.expectOne({ method: 'POST', url: '/api/import' }));
    post.flush({ created: [], existing: ['MP-1001'], orders: [released] });

    const refresh = await vi.waitFor(() => http.expectOne('/api/orders'));
    refresh.flush({ orders: [released] });

    await fixture.whenStable();
    fixture.detectChanges();

    const text = (fixture.nativeElement as HTMLElement).textContent ?? '';
    expect(text).toContain('Заказ уже был импортирован: MP-1001 (статус: Выдан).');
  });

  it('shows the API error message when an import fails', async () => {
    const fixture = TestBed.createComponent(App);
    fixture.detectChanges();
    http.expectOne('/api/orders').flush({ orders: [] });
    fixture.detectChanges();

    const file = new File(['{"orders":'], 'broken.json', { type: 'application/json' });
    const input = fixture.nativeElement.querySelector('input[type="file"]') as HTMLInputElement;
    Object.defineProperty(input, 'files', { value: [file], configurable: true });

    input.dispatchEvent(new Event('change'));

    const post = await vi.waitFor(() => http.expectOne({ method: 'POST', url: '/api/import' }));
    post.flush({ error: 'Invalid JSON: Syntax error' }, { status: 400, statusText: 'Bad Request' });

    await fixture.whenStable();
    fixture.detectChanges();

    const text = (fixture.nativeElement as HTMLElement).textContent ?? '';
    expect(text).toContain('Ошибка: не удалось импортировать «broken.json».');
    expect(text).toContain('Invalid JSON: Syntax error');
  });

  it('shows an inline error when the orders list cannot be loaded', async () => {
    const fixture = TestBed.createComponent(App);
    fixture.detectChanges();

    http.expectOne('/api/orders').flush({}, { status: 503, statusText: 'Service Unavailable' });

    await fixture.whenStable();
    fixture.detectChanges();

    const text = (fixture.nativeElement as HTMLElement).textContent ?? '';
    expect(text).toContain(
      'Не удалось загрузить заказы: не удалось загрузить список заказов. HTTP 503.',
    );
  });

  it('polls every 5 seconds and shows a release made at the checkout', async () => {
    vi.useFakeTimers();
    try {
      const fixture = TestBed.createComponent(App);
      fixture.detectChanges();
      http.expectOne('/api/orders').flush({ orders: [newOrder] });
      await fixture.whenStable();
      fixture.detectChanges();

      // The cashier releases the order; the next poll must pick it up.
      vi.advanceTimersByTime(5_000);
      http.expectOne('/api/orders').flush({ orders: [{ ...newOrder, status: 'RELEASED' }] });
      await fixture.whenStable();
      fixture.detectChanges();

      const text = (fixture.nativeElement as HTMLElement).textContent ?? '';
      expect(text).toContain('Автообновление каждые 5 с');
      expect(text).toContain('Выдан');

      // No extra requests until the next interval.
      vi.advanceTimersByTime(4_999);
      expect(() => http.expectOne('/api/orders')).toThrow();
    } finally {
      vi.useRealTimers();
    }
  });
});
